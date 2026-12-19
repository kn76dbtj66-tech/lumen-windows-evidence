#include "lumen/camdepth/camdepth.hpp"
#include "lumen/viz2/camera_path2.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <sstream>
namespace lumen::camdepth {
namespace {
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
std::string json_esc(std::string_view s){std::string o;for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}return o;}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"cam":o;}
// first integer (optionally decimal) before/after a marker word
bool num_near(const std::string& t,const std::vector<std::string>& marks,double& out){
 for(auto&m:marks){size_t p=t.find(m);if(p==std::string::npos)continue;
  // number immediately before marker wins ("3 secondi", "24 fixture", "80%")
  size_t e=p;while(e>0&&(t[e-1]==' '))e--;size_t b=e;
  while(b>0&&(std::isdigit((unsigned char)t[b-1])||t[b-1]=='.'||t[b-1]==','))b--;
  if(b<e&&e-b<=8){std::string n=t.substr(b,e-b);std::replace(n.begin(),n.end(),',','.');try{out=std::stod(n);return true;}catch(...){}}
  // else number after label marker ("fade 3", "cue 2.5")
  for(size_t i=p+m.size();i<std::min(t.size(),p+m.size()+6);i++){
   if(std::isdigit((unsigned char)t[i])){out=std::stod(t.substr(i));return true;}
   if(t[i]!=' '&&t[i]!=':'&&t[i]!='=')break;}}
 return false;}
} // namespace
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.scene,{"concert","theatre","club","broadcast","corporate","worship","custom"}))return bad("scene non valida");
 if(!in_list(x.rig,{"orbit","dolly","crane","static","flythrough","figure-eight","dolly-zoom","top"}))return bad("rig non valido");
 if(!in_list(x.look_mode,{"keyframed","fixed","track","ahead"}))return bad("look-mode non valido");
 if(x.fov_deg<10||x.fov_deg>120)return bad("fov 10..120");
 if(x.azimuth_deg<0||x.azimuth_deg>359)return bad("azimuth 0..359");
 if(x.smoothing_pct<0||x.smoothing_pct>100)return bad("smoothing 0..100");
 if(x.keyframe_count<0||x.keyframe_count>64)return bad("keyframe 0..64");
 if(x.speed_pct<0||x.speed_pct>100)return bad("velocita 0..100");
 if(x.duration_ms<0||x.duration_ms>120000)return bad("durata 0..120000ms");
 if(x.loop_delay_ms<0||x.loop_delay_ms>30000)return bad("loop-delay 0..30000ms");
 if(x.radius_m_x10<0||x.radius_m_x10>500)return bad("raggio 0..50.0m");
 if(x.fixture_count<0||x.fixture_count>512)return bad("fixture 0..512");
 if(x.max_angular_x10<0||x.max_angular_x10>900)return bad("angolare oltre cap sicurezza 90.0deg/s");
 if(x.keepout_count<0||x.keepout_count>32)return bad("keep-out 0..32");
 if(x.quality_pct<0||x.quality_pct>100)return bad("qualita 0..100");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF)");
 return true;
}
Stats stats(const Profile& x){
 Stats s;s.valid=validate(x);
 s.safety_ok=s.valid&&x.max_angular_x10<=900;
 s.coverage=x.fixture_count;
 s.motion_pct=clampi((x.speed_pct*6+x.keyframe_count*2+(x.rig=="static"?0:200))/10,0,100);
 s.framing_pct=clampi(100-std::abs(x.fov_deg-50)-std::abs(x.smoothing_pct-50)/2,0,100);
 s.total_time_ms=x.duration_ms+x.loop_delay_ms;
 int w=0;
 if(x.fixture_count==0)w++;
 if(x.rig!="static"&&x.keyframe_count<2)w++;
 if(x.quality_pct<40)w++;
 if(x.description.empty())w++;
 if((x.rig=="orbit"||x.rig=="figure-eight")&&x.radius_m_x10==0)w++;
 if(x.rig!="static"&&x.duration_ms==0)w++;
 if(x.duration_ms>60000)w++;
 if(x.max_angular_x10>=900)w++;
 if(x.fov_deg>100)w++;
 if((x.rig=="flythrough"||x.rig=="crane")&&x.keepout_count==0)w++;
 if(x.smoothing_pct==0&&x.speed_pct>70)w++;
 s.warnings=w;
 s.score=clampi((x.quality_pct*5+s.framing_pct*2+(x.fixture_count>0?100:0)*2+(100-w*12))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.fixture_count>0&&(x.rig=="static"||x.keyframe_count>=2)&&x.quality_pct>=40;
 s.state=!s.valid?"blocked":s.stageable&&w<=2?"ready":"review";
 return s;
}
PathMetrics path_metrics(const Profile& x){
 PathMetrics m;
 double dur=std::max(1.0,std::min(120.0,x.duration_ms/1000.0));
 double rad=std::max(2.0,x.radius_m_x10/10.0);
 double h=2.0+x.smoothing_pct/25.0;
 viz2::CameraPath path;
 if(x.rig=="figure-eight")
  path=viz2::presetFigureEight({0,1.5,0},rad*2,rad,h,dur);
 else if(x.rig=="dolly-zoom")
  path=viz2::presetDollyZoom({0,h,rad},{0,h,rad/2},{0,1.5,0},
                              (double)x.fov_deg,dur);
 else{
  std::vector<viz2::Vec3> wp;
  int n=std::max(3,std::min(12,x.keyframe_count));
  double a0=x.azimuth_deg*3.141592653589793/180.0;
  for(int i=0;i<n;i++){double a=a0+i*6.283185307179586/n;
   double r=(x.rig=="dolly")?rad*(1.0-0.5*i/(n-1)):rad;
   double y=(x.rig=="crane")?1.0+h*i/(n-1):(x.rig=="top"?12.0:h);
   wp.push_back({r*std::sin(a),y,r*std::cos(a)});}
  if(x.rig=="static")wp={{0,h,rad},{0,h,rad},{0,h,rad}};
  path=viz2::presetFlythrough(wp,{0,1.5,0},dur,(double)x.fov_deg);}
 auto an=viz2::analyzePath(path,{},96);
 m.length_m=an.lengthM;m.max_speed_mps=an.maxSpeedMps;
 m.max_angular_deg_s=an.maxAngularDegPerSec;
 m.min_height_m=an.minHeightM;m.max_height_m=an.maxHeightM;
 m.warnings=(int)an.warnings.size();
 return m;
}
Profile generate(std::string_view description,std::string_view purpose){
 Profile p;std::string t=lower(description);int signals=0;
 p.description=std::string(description);
 p.scene=in_list(purpose,{"concert","theatre","club","broadcast","corporate","worship","custom"})?std::string(purpose):"custom";
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"concerto","concert"},{"concert","concert"},{"teatro","theatre"},{"theatre","theatre"},{"theater","theatre"},
   {"club","club"},{"discoteca","club"},{"tv","broadcast"},{"broadcast","broadcast"},{"azienda","corporate"},{"corporate","corporate"},
   {"chiesa","worship"},{"worship","worship"},{"matrimonio","corporate"},{"wedding","corporate"}})
  if(has(t,k.first)){p.scene=k.second;signals++;break;}
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"figura otto","figure-eight"},{"figure-eight","figure-eight"},{"figure eight","figure-eight"},
   {"vertigo","dolly-zoom"},{"dolly-zoom","dolly-zoom"},{"dolly zoom","dolly-zoom"},{"sorvolo","flythrough"},{"flythrough","flythrough"},
   {"gru","crane"},{"crane","crane"},{"carrello","dolly"},{"dolly","dolly"},{"dall'alto","top"},{"top shot","top"},{"zenitale","top"},
   {"orbita","orbit"},{"orbit","orbit"},{"statica","static"},{"static","static"},{"fissa","static"}})
  if(has(t,k.first)){p.rig=k.second;signals++;break;}
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"insegui","track"},{"track","track"},{"seguimento","track"},
   {"sguardo avanti","ahead"},{"look ahead","ahead"},{"ahead","ahead"},{"bersaglio fisso","fixed"},{"fixed target","fixed"}})
  if(has(t,k.first)){p.look_mode=k.second;signals++;break;}
 if(has(t,"lenta")||has(t,"slow")||has(t,"delicat")||has(t,"soft")){p.speed_pct=15;p.smoothing_pct=75;signals++;}
 if(has(t,"veloce")||has(t,"fast")||has(t,"energia")||has(t,"energy")){p.speed_pct=80;p.smoothing_pct=30;signals++;}
 if(has(t,"grandangolo")||has(t,"wide")){p.fov_deg=85;signals++;}
 if(has(t,"teleobiettivo")||has(t,"telephoto")||has(t,"stretto")){p.fov_deg=28;signals++;}
 double v=0;
 if(num_near(t,{"fov","gradi","degrees"},v)&&v>=10&&v<=120){p.fov_deg=(int)std::lround(v);signals++;}
 if(num_near(t,{"secondi","seconds","durata","duration"},v)&&v>0&&v<=120){p.duration_ms=clampi((int)std::lround(v*1000),0,120000);signals++;}
 if(num_near(t,{"metri","meters","raggio","radius"},v)&&v>=0&&v<=50){p.radius_m_x10=clampi((int)std::lround(v*10),0,500);signals++;}
 if(num_near(t,{"fixture","proiettori","fari","luci"},v)&&v>=0&&v<=512){p.fixture_count=(int)v;signals++;}
 if(num_near(t,{"keyframe","chiavi","punti"},v)&&v>=0&&v<=64){p.keyframe_count=(int)v;signals++;}
 if(num_near(t,{"%","velocita","speed"},v)){p.speed_pct=clampi((int)std::lround(v),0,100);signals++;}
 // quality measured by real viz2 analysis of the preset path
 auto m=path_metrics(p);
 int q=clampi(50+signals*7-m.warnings*6,5,98);
 if(m.max_angular_deg_s>p.max_angular_x10/10.0)q-=10;
 if(m.max_speed_mps>8.0)q-=5;
 p.quality_pct=clampi(q,0,100);
 p.id="cam-"+slug(p.scene+"-"+p.rig+"-"+p.look_mode);
 p.name=p.scene+" "+p.rig+" "+p.look_mode;
 p.tags={p.scene,p.rig};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto orbita lenta insegui, 18 metri, durata 24 secondi, 32 fixture","concert"));
 profiles_.back().id="cam-concert-orbit";profiles_.back().name="Concert Orbit Track";profiles_.back().favorite=true;
 add(generate("club sorvolo veloce grandangolo, durata 16 secondi, 40 fixture","club"));
 profiles_.back().id="cam-club-flythrough";profiles_.back().name="Club Flythrough Wide";
 add(generate("teatro carrello delicato teleobiettivo, durata 30 secondi, 16 fixture","theatre"));
 profiles_.back().id="cam-theatre-dolly";profiles_.back().name="Theatre Dolly Tele";profiles_.back().locked=true;
 add(generate("broadcast statica bersaglio fisso, 20 fixture","broadcast"));
 profiles_.back().id="cam-broadcast-static";profiles_.back().name="Broadcast Static Fixed";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert Orbit";templates_.back().locked=false;
 log("init 4 rig camera generati da descrizione");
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
bool Registry::set_favorite(std::string_view id,bool v,std::string* err){auto*p=find_mut(id);if(!p){if(err)*err="non trovato";return false;}if(p->locked&&v!=p->favorite){/* favorite allowed on locked */}p->favorite=v;log("favorite");return true;}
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
  else if(op=="fov")c.fov_deg=clampi(c.fov_deg+num,10,120);
  else if(op=="azimuth")c.azimuth_deg=((c.azimuth_deg+num)%360+360)%360;
  else if(op=="smoothing")c.smoothing_pct=clampi(c.smoothing_pct+num,0,100);
  else if(op=="keyframes")c.keyframe_count=clampi(c.keyframe_count+num,0,64);
  else if(op=="speed")c.speed_pct=clampi(c.speed_pct+num,0,100);
  else if(op=="duration")c.duration_ms=clampi(c.duration_ms+num,0,120000);
  else if(op=="loop-delay")c.loop_delay_ms=clampi(c.loop_delay_ms+num,0,30000);
  else if(op=="radius")c.radius_m_x10=clampi(c.radius_m_x10+num,0,500);
  else if(op=="fixtures")c.fixture_count=clampi(c.fixture_count+num,0,512);
  else if(op=="angular")c.max_angular_x10=clampi(c.max_angular_x10+num,0,900);
  else if(op=="keepout")c.keepout_count=clampi(c.keepout_count+num,0,32);
  else if(op=="scene")c.scene=std::string(arg);
  else if(op=="rig")c.rig=std::string(arg);
  else if(op=="look-mode")c.look_mode=std::string(arg);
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
  if(!t.empty()&&lower(p.id+" "+p.name+" "+p.scene+" "+p.rig+" "+p.look_mode+" "+p.description+" "+p.note).find(t)==std::string::npos)continue;
  o.push_back(p);}
 auto key=[&](const Profile&p)->double{switch(sort_idx){case 1:return p.fov_deg;case 2:return p.azimuth_deg;
  case 3:return p.radius_m_x10;case 4:return p.quality_pct;case 5:return p.fixture_count;case 6:return stats(p).score;default:return 0;}};
 if(sort_idx==0){if(desc)std::reverse(o.begin(),o.end());return o;}  // registry order
 std::stable_sort(o.begin(),o.end(),[&](const Profile&a,const Profile&b){
  if(sort_idx==7)return desc?lower(a.name)>lower(b.name):lower(a.name)<lower(b.name);
  return desc?key(a)>key(b):key(a)<key(b);});
 return o;
}
std::vector<std::string> Registry::diagnostics()const{
 std::vector<std::string> o;
 if(profiles_.empty())o.push_back("registry vuoto: nessun rig camera");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.scene+"/"+p.rig+"/"+p.look_mode]++;
  if(p.fixture_count==0)o.push_back(p.id+": nessuna fixture inquadrata");
  if(p.rig!="static"&&p.keyframe_count<2)o.push_back(p.id+": path con meno di 2 keyframe");
  if(p.quality_pct<40)o.push_back(p.id+": qualita path bassa (analisi viz2), rivedere rig");
  if(p.description.empty())o.push_back(p.id+": descrizione sorgente assente");
  if((p.rig=="orbit"||p.rig=="figure-eight")&&p.radius_m_x10==0)o.push_back(p.id+": orbita con raggio zero");
  if(p.rig!="static"&&p.duration_ms==0)o.push_back(p.id+": durata path zero");
  if(p.duration_ms>60000)o.push_back(p.id+": durata oltre 60s");
  if(p.max_angular_x10>=900)o.push_back(p.id+": cap angolare al limite sicurezza 90.0deg/s");
  if(p.fov_deg>100)o.push_back(p.id+": FOV oltre 100 gradi (distorsione)");
  if((p.rig=="flythrough"||p.rig=="crane")&&p.keepout_count==0)o.push_back(p.id+": nessun keep-out dichiarato");
  if(p.smoothing_pct==0&&p.speed_pct>70)o.push_back(p.id+": veloce senza smoothing");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo scene/rig/look duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,scene,rig,look_mode,fov,azimuth,smoothing,keyframes,speed,duration_ms,radius_m,fixtures,max_angular_x10,keepout,quality,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.scene<<","<<p.rig<<","<<p.look_mode<<","<<p.fov_deg<<","<<p.azimuth_deg<<","<<p.smoothing_pct<<","<<p.keyframe_count<<","<<p.speed_pct<<","<<p.duration_ms<<","<<(p.radius_m_x10/10)<<"."<<(p.radius_m_x10%10)<<","<<p.fixture_count<<","<<p.max_angular_x10<<","<<p.keepout_count<<","<<p.quality_pct<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Camera rig Quick3D (M8.01, TX OFF)\n\n| id | name | scene | rig | radius_m | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.scene<<" | "<<p.rig<<" | "<<(p.radius_m_x10/10)<<"."<<(p.radius_m_x10%10)<<" | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Camera rig: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.scene<<"/"<<p.rig<<"/"<<p.look_mode<<"] raggio "<<(p.radius_m_x10/10)<<"."<<(p.radius_m_x10%10)<<"m grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.scene<<"|"<<p.rig<<"|"<<p.look_mode
  <<"|"<<p.fov_deg<<"|"<<p.azimuth_deg<<"|"<<p.smoothing_pct<<"|"<<p.keyframe_count<<"|"<<p.speed_pct
  <<"|"<<p.duration_ms<<"|"<<p.loop_delay_ms<<"|"<<p.radius_m_x10<<"|"<<p.fixture_count<<"|"<<p.max_angular_x10
  <<"|"<<p.keepout_count<<"|"<<p.quality_pct<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:23u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.scene=t[3];p.rig=t[4];p.look_mode=t[5];
  p.fov_deg=std::stoi(t[6]);p.azimuth_deg=std::stoi(t[7]);p.smoothing_pct=std::stoi(t[8]);
  p.keyframe_count=std::stoi(t[9]);p.speed_pct=std::stoi(t[10]);p.duration_ms=std::stoi(t[11]);
  if(v1){p.loop_delay_ms=0;p.radius_m_x10=180;p.fixture_count=24;p.max_angular_x10=450;p.keepout_count=2;p.quality_pct=50;p.output_enabled=0;}
  else{p.loop_delay_ms=std::stoi(t[12]);p.radius_m_x10=std::stoi(t[13]);p.fixture_count=std::stoi(t[14]);
   p.max_angular_x10=std::stoi(t[15]);p.keepout_count=std::stoi(t[16]);p.quality_pct=std::stoi(t[17]);
   p.output_enabled=std::stoi(t[18]);p.description=unesc(t[19]);
   p.tags=t[20].empty()?std::vector<std::string>{}:split_raw(t[20],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[21]);p.locked=t[22]=="1";if(t.size()>23)p.favorite=t[23]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-CAMDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-CAMDEPTH-2"&&lines[0]!="LUMEN-CAMDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-CAMDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("modelOnly=",0)==0)continue;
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
 std::ostringstream o;o<<"camdepth: "<<profiles_.size()<<" rig camera, "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.scene<<"/"<<p.rig<<" raggio "<<(p.radius_m_x10/10)<<"."<<(p.radius_m_x10%10)
  <<"m qualita "<<p.quality_pct<<" grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string desc=std::string(purpose)+" "+std::string(tags);
 if(energy>=75)desc+=" veloce energia";
 else if(energy>0&&energy<=30)desc+=" lenta delicato";
 Profile g=generate(desc,purpose);
 // unique id not colliding / not teach-excluded signature
 std::string base=g.id;int k=1;
 auto excluded=[&](const Profile&p){std::string sig=p.scene+"/"+p.rig+"/"+p.look_mode;
  return std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end();};
 if(excluded(g)){ // variant edit: shift rig deterministically
  g.rig=g.rig=="orbit"?"dolly":"orbit";g.azimuth_deg=(g.azimuth_deg+140)%360;g.id="cam-"+slug(g.scene+"-"+g.rig+"-"+g.look_mode);}
 while(find(g.id))g.id=base+"-"+std::to_string(++k);
 if(fav_only){bool any=false;for(auto&p:profiles_)if(p.favorite)any=true;
  if(!any){if(err)*err="nessun preferito come riferimento";return std::nullopt;}}
 Proposal pr;pr.profile=g;pr.purpose=std::string(purpose);
 pr.score=stats(g).score/100.0;
 pr.rationale="generato da descrizione '"+desc+"': scene "+g.scene+", rig "+g.rig+
  ", look "+g.look_mode+", qualita viz2 "+std::to_string(g.quality_pct)+"%";
 return pr;
}
std::string Registry::preview(const Proposal& p)const{
 auto s=stats(p.profile);auto m=path_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima camera "<<p.profile.name<<" ["<<p.profile.scene<<"/"<<p.profile.rig<<"/"<<p.profile.look_mode
  <<"] raggio "<<(p.profile.radius_m_x10/10)<<"."<<(p.profile.radius_m_x10%10)<<"m fov "<<p.profile.fov_deg
  <<" durata "<<p.profile.duration_ms<<"ms path "<<m.length_m<<"m vmax "<<m.max_speed_mps
  <<"m/s angmax "<<m.max_angular_deg_s<<"deg/s grade "<<s.grade<<" "<<s.state<<" (registry only, TX OFF)";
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
 std::string sig=p.profile.scene+"/"+p.profile.rig+"/"+p.profile.look_mode;
 if(verdict=="reject"){if(std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)==teach_excluded_.end())
   teach_excluded_.push_back(sig);log("teach reject");return true;}
 if(verdict=="accept"){teach_excluded_.erase(std::remove(teach_excluded_.begin(),teach_excluded_.end(),sig),teach_excluded_.end());
  log("teach accept");return true;}
 if(err)*err="verdict non valido (accept|reject)";return false;
}
std::string Registry::explain(const Proposal& p)const{
 return "Explain: "+p.rationale+"; score "+std::to_string(p.score)+
  "; safety angolare<=90.0deg/s, output OFF; apply scrive solo nel registry (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);
 if(p->fixture_count==0){if(err)*err="stage rifiutato: nessuna fixture inquadrata";return false;}
 if(p->rig!="static"&&p->keyframe_count<2){if(err)*err="stage rifiutato: path senza keyframe";return false;}
 if(p->quality_pct<40){if(err)*err="stage rifiutato: qualita path bassa";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:camera:"+p->id+":rig"+p->rig+":txOff";
 log("stage intent "+std::string(id));return true;
}
bool Registry::request_output(bool on,std::string* err)const{
 if(on){if(err)*err="output ON rifiutata da interlock TX OFF";return false;}return true;
}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,std::string_view tag,bool fav,bool locked)const{
 auto shown=search(text,sort_idx,desc,tag,fav,locked);
 std::ostringstream o;o<<"{\"txOff\":true,\"intentOnly\":true,\"count\":"<<profiles_.size()
  <<",\"shown\":"<<shown.size()<<",\"profiles\":[";
 for(size_t i=0;i<shown.size();i++){auto&p=shown[i];auto s=stats(p);if(i)o<<",";
  o<<"{\"id\":\""<<json_esc(p.id)<<"\",\"name\":\""<<json_esc(p.name)<<"\",\"scene\":\""<<p.scene
   <<"\",\"rig\":\""<<p.rig<<"\",\"lookMode\":\""<<p.look_mode<<"\",\"description\":\""<<json_esc(p.description)
   <<"\",\"fovDeg\":"<<p.fov_deg<<",\"azimuthDeg\":"<<p.azimuth_deg<<",\"smoothingPct\":"<<p.smoothing_pct
   <<",\"keyframeCount\":"<<p.keyframe_count<<",\"speedPct\":"<<p.speed_pct<<",\"durationMs\":"<<p.duration_ms
   <<",\"loopDelayMs\":"<<p.loop_delay_ms<<",\"radiusMX10\":"<<p.radius_m_x10<<",\"fixtureCount\":"<<p.fixture_count
   <<",\"maxAngularX10\":"<<p.max_angular_x10<<",\"keepoutCount\":"<<p.keepout_count<<",\"qualityPct\":"<<p.quality_pct
   <<",\"grade\":\""<<s.grade<<"\",\"state\":\""<<s.state<<"\",\"score\":"<<s.score
   <<",\"warnings\":"<<s.warnings<<",\"locked\":"<<(p.locked?"true":"false")
   <<",\"favorite\":"<<(p.favorite?"true":"false")<<",\"note\":\""<<json_esc(p.note)<<"\",\"tags\":[";
  for(size_t j=0;j<p.tags.size();j++){if(j)o<<",";o<<"\""<<json_esc(p.tags[j])<<"\"";}
  o<<"]}";}
 o<<"],\"templates\":[";
 for(size_t i=0;i<templates_.size();i++){if(i)o<<",";o<<"{\"id\":\""<<json_esc(templates_[i].id)<<"\",\"name\":\""<<json_esc(templates_[i].name)<<"\"}";}
 o<<"],\"savedSearches\":[";
 auto names=saved_search_names();
 for(size_t i=0;i<names.size();i++){if(i)o<<",";o<<"\""<<json_esc(names[i])<<"\"";}
 o<<"],\"diagnostics\":[";
 auto diag=diagnostics();
 for(size_t i=0;i<diag.size();i++){if(i)o<<",";o<<"\""<<json_esc(diag[i])<<"\"";}
 o<<"],\"audit\":[";
 size_t from=audit_.size()>12?audit_.size()-12:0;
 for(size_t i=from;i<audit_.size();i++){if(i>from)o<<",";o<<"\""<<json_esc(audit_[i])<<"\"";}
 o<<"],\"staged\":\""<<json_esc(staged_)<<"\"}";
 return o.str();
}
} // namespace lumen::camdepth

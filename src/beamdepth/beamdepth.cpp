#include "lumen/beamdepth/beamdepth.hpp"
#include "lumen/beams/beams.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <sstream>
namespace lumen::beamdepth {
namespace {
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
std::string json_esc(std::string_view s){std::string o;for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}return o;}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"beam":o;}
bool num_near(const std::string& t,const std::vector<std::string>& marks,double& out){
 for(auto&m:marks){size_t p=t.find(m);if(p==std::string::npos)continue;
  size_t e=p;while(e>0&&(t[e-1]==' '))e--;size_t b=e;
  while(b>0&&(std::isdigit((unsigned char)t[b-1])||t[b-1]=='.'||t[b-1]==','))b--;
  if(b<e&&e-b<=8){std::string n=t.substr(b,e-b);std::replace(n.begin(),n.end(),',','.');try{out=std::stod(n);return true;}catch(...){}}
  for(size_t i=p+m.size();i<std::min(t.size(),p+m.size()+6);i++){
   if(std::isdigit((unsigned char)t[i])){out=std::stod(t.substr(i));return true;}
   if(t[i]!=' '&&t[i]!=':'&&t[i]!='=')break;}}
 return false;}
int rgb_r(int v){return v/1000000;} int rgb_g(int v){return (v/1000)%1000;} int rgb_b(int v){return v%1000;}
} // namespace
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.scene,{"concert","theatre","club","broadcast","corporate","worship","custom"}))return bad("scene non valida");
 if(!in_list(x.shape,{"pencil","narrow","medium","wide","wash","fan","cross","aerial"}))return bad("shape non valida");
 if(!in_list(x.view_mode,{"front","side","both"}))return bad("view-mode non valido");
 if(x.beam_count<0||x.beam_count>32)return bad("fasci 0..32");
 if(x.inner_deg<1||x.inner_deg>60)return bad("cono interno 1..60");
 if(x.outer_deg<2||x.outer_deg>80)return bad("cono esterno 2..80");
 if(x.outer_deg<=x.inner_deg)return bad("cono esterno deve superare interno");
 if(x.zoom_pct<0||x.zoom_pct>100)return bad("zoom 0..100");
 if(x.focus_pct<0||x.focus_pct>100)return bad("focus 0..100");
 if(x.iris_pct<0||x.iris_pct>100)return bad("iris 0..100");
 if(x.intensity_pct<0||x.intensity_pct>100)return bad("intensita 0..100");
 if(x.pan_deg<-270||x.pan_deg>270)return bad("pan -270..270");
 if(x.tilt_deg<-20||x.tilt_deg>135)return bad("tilt -20..135");
 if(rgb_r(x.color_rgb)<0||rgb_r(x.color_rgb)>100||rgb_g(x.color_rgb)>100||rgb_b(x.color_rgb)>100||x.color_rgb<0)
  return bad("colore RGB impacchettato non valido");
 if(x.strobe_hz_x10<0||x.strobe_hz_x10>30)return bad("strobe oltre cap fotosicurezza 3.0Hz");
 if(x.gobo_id<-1||x.gobo_id>63)return bad("gobo -1..63");
 if(x.quality_pct<0||x.quality_pct>100)return bad("qualita 0..100");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF)");
 // cross-check one centre beam against the real beams validator
 beams::BeamFixture b;b.innerDeg=x.inner_deg;b.outerDeg=x.outer_deg;
 b.panDeg=x.pan_deg;b.tiltDeg=x.tilt_deg;b.zoom01=x.zoom_pct/100.0;
 b.focus01=x.focus_pct/100.0;b.iris01=x.iris_pct/100.0;
 b.intensity01=x.intensity_pct/100.0;b.strobeHz=x.strobe_hz_x10/10.0;
 b.goboPatternId=x.gobo_id;
 b.color={rgb_r(x.color_rgb)/100.0,rgb_g(x.color_rgb)/100.0,rgb_b(x.color_rgb)/100.0};
 std::string why;if(!beams::BeamScene::validate(b,&why))return bad("beams validate rifiuta il fascio centrale");
 return true;
}
Stats stats(const Profile& x){
 Stats s;s.valid=validate(x);
 s.safety_ok=s.valid&&x.strobe_hz_x10<=30;
 s.coverage=x.beam_count;
 s.spread_pct=clampi(x.outer_deg*100/80,0,100);
 s.color_pct=clampi((rgb_r(x.color_rgb)+rgb_g(x.color_rgb)+rgb_b(x.color_rgb))/3,0,100);
 s.cone_ratio_pct=x.outer_deg?clampi(x.inner_deg*100/x.outer_deg,0,100):0;
 int w=0;
 if(x.beam_count==0)w++;
 if(x.intensity_pct==0)w++;
 if(x.iris_pct==0)w++;
 if(x.quality_pct<40)w++;
 if(x.description.empty())w++;
 if(x.outer_deg>60)w++;
 if(x.strobe_hz_x10>=30)w++;
 if(x.shape=="wash"&&x.gobo_id>=0)w++;
 if(x.shape=="pencil"&&x.outer_deg>20)w++;
 if(x.color_rgb==0)w++;
 if(x.focus_pct==0&&x.shape=="wash")w++;
 s.warnings=w;
 s.score=clampi((x.quality_pct*5+s.spread_pct+(x.beam_count>0?100:0)*2+(100-w*12))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.beam_count>0&&x.intensity_pct>0&&x.quality_pct>=40;
 s.state=!s.valid?"blocked":s.stageable&&w<=2?"ready":"review";
 return s;
}
RenderMetrics render_metrics(const Profile& x){
 RenderMetrics m;
 beams::BeamScene scene;
 int n=clampi(x.beam_count,1,beams::kMaxBeams);
 scene.setBeamCount(n);
 scene.setQuality(n>16?2:1);  // std 96x54 (max16) / high 160x90 (max32): no truncation
 scene.setView(x.view_mode=="side"?1:0);
 for(int i=0;i<n;i++){
  beams::BeamFixture b;
  double t=n>1?(double)i/(n-1)-0.5:0.0;  // -0.5..0.5 across rig
  b.id=i;b.origin={t*12.0,6.0,-2.0};
  double fan=(x.shape=="fan"||x.shape=="aerial")?t*70.0:
             (x.shape=="cross")?(i%2?35.0:-35.0):t*24.0;
  b.panDeg=std::max(-270.0,std::min(270.0,x.pan_deg+fan));
  b.tiltDeg=std::max(-20.0,std::min(135.0,
      x.tilt_deg+((x.shape=="cross"&&i%2)?10.0:0.0)));
  b.innerDeg=x.inner_deg;b.outerDeg=x.outer_deg;
  b.zoom01=x.zoom_pct/100.0;b.focus01=x.focus_pct/100.0;
  b.iris01=x.iris_pct/100.0;b.intensity01=x.intensity_pct/100.0;
  b.shutter01=1.0;b.strobeHz=x.strobe_hz_x10/10.0;b.strobeDuty01=0.5;
  b.goboPatternId=x.gobo_id;
  b.color={rgb_r(x.color_rgb)/100.0,rgb_g(x.color_rgb)/100.0,
           rgb_b(x.color_rgb)/100.0};
  b.enabled=x.intensity_pct>0;
  scene.setBeam(i,b);
 }
 const auto& r=scene.render();
 m.checksum=r.checksum;m.mean_luminance=r.meanLuminance;
 m.max_luminance=r.maxLuminance;m.beams_rendered=r.beamsRendered;
 m.beams_truncated=r.beamsTruncated;
 if(n>0){auto g=beams::BeamScene::geometryOf(scene.beams()[n/2]);
  m.base_radius_m=g.baseRadius;m.length_m=g.length;
  m.eff_outer_deg=g.effOuterDeg;
  m.surface=g.surface==beams::Surface::Floor?"floor":
            g.surface==beams::Surface::Wall?"wall":"none";}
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
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"matita","pencil"},{"pencil","pencil"},{"stretto","narrow"},{"narrow","narrow"},
   {"ventaglio","fan"},{"fan","fan"},{"incroci","cross"},{"cross","cross"},{"aerei","aerial"},{"aerial","aerial"},
   {"wash","wash"},{"largo","wide"},{"wide","wide"},{"medio","medium"},{"medium","medium"}})
  if(has(t,k.first)){p.shape=k.second;signals++;break;}
 if(p.shape=="pencil"){p.inner_deg=3;p.outer_deg=8;}
 else if(p.shape=="narrow"){p.inner_deg=6;p.outer_deg=14;}
 else if(p.shape=="wide"||p.shape=="wash"){p.inner_deg=25;p.outer_deg=50;p.focus_pct=80;}
 else if(p.shape=="fan"||p.shape=="aerial"){p.inner_deg=5;p.outer_deg=12;}
 else if(p.shape=="cross"){p.inner_deg=7;p.outer_deg=16;}
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"laterale","side"},{"side view","side"},{"frontale","front"},{"front view","front"},{"entrambe","both"},{"both views","both"}})
  if(has(t,k.first)){p.view_mode=k.second;signals++;break;}
 for(auto k:std::vector<std::tuple<const char*,int,int,int>>{
   {"rosso",100,10,10},{"red",100,10,10},{"blu",10,20,100},{"blue",10,20,100},
   {"verde",10,100,30},{"green",10,100,30},{"ambra",100,60,10},{"amber",100,60,10},
   {"magenta",100,10,80},{"ciano",10,90,100},{"cyan",10,90,100},
   {"bianco",100,100,100},{"white",100,100,100},{"viola",60,10,100},{"purple",60,10,100}})
  if(has(t,std::get<0>(k))){p.color_rgb=std::get<1>(k)*1000000+std::get<2>(k)*1000+std::get<3>(k);signals++;break;}
 if(has(t,"strobo")||has(t,"strobe")){p.strobe_hz_x10=20;signals++;}
 if(has(t,"gobo")){p.gobo_id=3;signals++;}
 if(has(t,"delicat")||has(t,"soft")||has(t,"morbido")){p.focus_pct=85;p.intensity_pct=60;signals++;}
 if(has(t,"energia")||has(t,"energy")||has(t,"potente")||has(t,"powerful")){p.intensity_pct=100;signals++;}
 double v=0;
 if(num_near(t,{"fasci","beams","proiettori","fixture"},v)&&v>=0&&v<=32){p.beam_count=(int)v;signals++;}
 if(num_near(t,{"gradi","degrees","cono","cone"},v)&&v>=2&&v<=80){
  p.outer_deg=(int)std::lround(v);p.inner_deg=clampi(p.outer_deg/2,1,60);
  if(p.inner_deg>=p.outer_deg)p.inner_deg=p.outer_deg-1;signals++;}
 if(num_near(t,{"%","intensita","intensity"},v)){p.intensity_pct=clampi((int)std::lround(v),0,100);signals++;}
 if(num_near(t,{"hz","strobo","strobe"},v)&&v>0){p.strobe_hz_x10=clampi((int)std::lround(v*10),0,30);signals++;}
 if(num_near(t,{"gobo"},v)&&v>=0&&v<=63){p.gobo_id=(int)v;signals++;}
 // quality measured by real beams raster of the generated look
 auto m=render_metrics(p);
 int q=clampi(50+signals*7-(m.beams_truncated>0?10:0),5,98);
 if(m.mean_luminance<=0.0)q-=15;
 if(m.max_luminance>0.98)q-=5;  // blown-out centre
 if(m.surface=="none")q-=5;
 p.quality_pct=clampi(q,0,100);
 p.id="beam-"+slug(p.scene+"-"+p.shape+"-"+p.view_mode);
 p.name=p.scene+" "+p.shape+" "+p.view_mode;
 p.tags={p.scene,p.shape};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto ventaglio blu 12 fasci cono 14 gradi","concert"));
 profiles_.back().id="beam-concert-fan";profiles_.back().name="Concert Fan Blue";profiles_.back().favorite=true;
 add(generate("club incroci magenta strobo 2 hz 16 fasci energia","club"));
 profiles_.back().id="beam-club-cross";profiles_.back().name="Club Cross Magenta";
 add(generate("teatro wash ambra delicato 8 fasci","theatre"));
 profiles_.back().id="beam-theatre-wash";profiles_.back().name="Theatre Wash Amber";profiles_.back().locked=true;
 add(generate("broadcast medio bianco frontale 6 fasci","broadcast"));
 profiles_.back().id="beam-broadcast-medium";profiles_.back().name="Broadcast Medium White";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert Fan";templates_.back().locked=false;
 log("init 4 look fasci generati da descrizione");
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
  else if(op=="beams")c.beam_count=clampi(c.beam_count+num,0,32);
  else if(op=="inner")c.inner_deg=clampi(c.inner_deg+num,1,60);
  else if(op=="outer")c.outer_deg=clampi(c.outer_deg+num,2,80);
  else if(op=="zoom")c.zoom_pct=clampi(c.zoom_pct+num,0,100);
  else if(op=="focus")c.focus_pct=clampi(c.focus_pct+num,0,100);
  else if(op=="iris")c.iris_pct=clampi(c.iris_pct+num,0,100);
  else if(op=="intensity")c.intensity_pct=clampi(c.intensity_pct+num,0,100);
  else if(op=="pan")c.pan_deg=clampi(c.pan_deg+num,-270,270);
  else if(op=="tilt")c.tilt_deg=clampi(c.tilt_deg+num,-20,135);
  else if(op=="strobe")c.strobe_hz_x10=clampi(c.strobe_hz_x10+num,0,30);
  else if(op=="gobo")c.gobo_id=clampi(c.gobo_id+num,-1,63);
  else if(op=="scene")c.scene=std::string(arg);
  else if(op=="shape")c.shape=std::string(arg);
  else if(op=="view-mode")c.view_mode=std::string(arg);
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
  if(!t.empty()&&lower(p.id+" "+p.name+" "+p.scene+" "+p.shape+" "+p.view_mode+" "+p.description+" "+p.note).find(t)==std::string::npos)continue;
  o.push_back(p);}
 auto key=[&](const Profile&p)->double{switch(sort_idx){case 1:return p.beam_count;case 2:return p.outer_deg;
  case 3:return p.intensity_pct;case 4:return p.quality_pct;case 5:return p.strobe_hz_x10;case 6:return stats(p).score;default:return 0;}};
 if(sort_idx==0){if(desc)std::reverse(o.begin(),o.end());return o;}
 std::stable_sort(o.begin(),o.end(),[&](const Profile&a,const Profile&b){
  if(sort_idx==7)return desc?lower(a.name)>lower(b.name):lower(a.name)<lower(b.name);
  return desc?key(a)>key(b):key(a)<key(b);});
 return o;
}
std::vector<std::string> Registry::diagnostics()const{
 std::vector<std::string> o;
 if(profiles_.empty())o.push_back("registry vuoto: nessun look fasci");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.scene+"/"+p.shape+"/"+p.view_mode]++;
  if(p.beam_count==0)o.push_back(p.id+": nessun fascio nel look");
  if(p.intensity_pct==0)o.push_back(p.id+": intensita zero (look nero)");
  if(p.iris_pct==0)o.push_back(p.id+": iris chiuso");
  if(p.quality_pct<40)o.push_back(p.id+": qualita raster bassa (analisi beams), rivedere cono/intensita");
  if(p.description.empty())o.push_back(p.id+": descrizione sorgente assente");
  if(p.outer_deg>60)o.push_back(p.id+": cono esterno oltre 60 gradi");
  if(p.strobe_hz_x10>=30)o.push_back(p.id+": strobe al cap fotosicurezza 3.0Hz");
  if(p.shape=="wash"&&p.gobo_id>=0)o.push_back(p.id+": gobo su wash (maschera poco leggibile)");
  if(p.shape=="pencil"&&p.outer_deg>20)o.push_back(p.id+": pencil con cono largo");
  if(p.color_rgb==0)o.push_back(p.id+": colore nero");
  if(p.focus_pct==0&&p.shape=="wash")o.push_back(p.id+": wash a bordo duro");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo scene/shape/view duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,scene,shape,view_mode,beams,inner_deg,outer_deg,zoom,focus,iris,intensity,pan,tilt,color_rgb,strobe_hz_x10,gobo,quality,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.scene<<","<<p.shape<<","<<p.view_mode<<","<<p.beam_count<<","<<p.inner_deg<<","<<p.outer_deg<<","<<p.zoom_pct<<","<<p.focus_pct<<","<<p.iris_pct<<","<<p.intensity_pct<<","<<p.pan_deg<<","<<p.tilt_deg<<","<<p.color_rgb<<","<<p.strobe_hz_x10<<","<<p.gobo_id<<","<<p.quality_pct<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Look fasci (M8.03, TX OFF)\n\n| id | name | scene | shape | beams | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.scene<<" | "<<p.shape<<" | "<<p.beam_count<<" | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Look fasci: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.scene<<"/"<<p.shape<<"/"<<p.view_mode<<"] fasci "<<p.beam_count<<" cono "<<p.inner_deg<<"/"<<p.outer_deg<<" grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.scene<<"|"<<p.shape<<"|"<<p.view_mode
  <<"|"<<p.beam_count<<"|"<<p.inner_deg<<"|"<<p.outer_deg<<"|"<<p.zoom_pct<<"|"<<p.focus_pct
  <<"|"<<p.iris_pct<<"|"<<p.intensity_pct<<"|"<<p.pan_deg<<"|"<<p.tilt_deg<<"|"<<p.color_rgb
  <<"|"<<p.strobe_hz_x10<<"|"<<p.gobo_id<<"|"<<p.quality_pct<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:24u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.scene=t[3];p.shape=t[4];p.view_mode=t[5];
  p.beam_count=std::stoi(t[6]);p.inner_deg=std::stoi(t[7]);p.outer_deg=std::stoi(t[8]);
  p.zoom_pct=std::stoi(t[9]);p.focus_pct=std::stoi(t[10]);p.iris_pct=std::stoi(t[11]);
  if(v1){p.intensity_pct=90;p.pan_deg=0;p.tilt_deg=25;p.color_rgb=100100100;p.strobe_hz_x10=0;p.gobo_id=-1;p.quality_pct=50;p.output_enabled=0;}
  else{p.intensity_pct=std::stoi(t[12]);p.pan_deg=std::stoi(t[13]);p.tilt_deg=std::stoi(t[14]);
   p.color_rgb=std::stoi(t[15]);p.strobe_hz_x10=std::stoi(t[16]);p.gobo_id=std::stoi(t[17]);
   p.quality_pct=std::stoi(t[18]);p.output_enabled=std::stoi(t[19]);p.description=unesc(t[20]);
   p.tags=t[21].empty()?std::vector<std::string>{}:split_raw(t[21],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[22]);p.locked=t[23]=="1";if(t.size()>24)p.favorite=t[24]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-BEAMDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-BEAMDEPTH-2"&&lines[0]!="LUMEN-BEAMDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-BEAMDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("modelOnly=",0)==0)continue;
  if(l.rfind("P|",0)==0){Profile p;if(!parse_line(l,p,v1)){if(err)*err="shapea profilo corrotta";return false;}np.push_back(std::move(p));}
  else if(l.rfind("T|",0)==0){Profile p;if(!parse_line("P"+l.substr(1),p,v1)){if(err)*err="shapea template corrotta";return false;}nt.push_back(std::move(p));}
  else if(l.rfind("S|",0)==0){auto t=split_raw(l,'|');if(t.size()<3){if(err)*err="saved search corrotta";return false;}ns.emplace_back(unesc(t[1]),unesc(t[2]));}
  else if(l.rfind("X|",0)==0)nx.push_back(unesc(l.substr(2)));
  else{if(err)*err="shapea sconosciuta nel codec";return false;}}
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
 std::ostringstream o;o<<"beamdepth: "<<profiles_.size()<<" look fasci, "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.scene<<"/"<<p.shape<<" fasci "<<p.beam_count
  <<" cono "<<p.inner_deg<<"/"<<p.outer_deg<<" qualita "<<p.quality_pct<<" grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string desc=std::string(purpose)+" "+std::string(tags);
 if(energy>=75)desc+=" energia potente";
 else if(energy>0&&energy<=30)desc+=" delicato morbido";
 Profile g=generate(desc,purpose);
 // unique id not colliding / not teach-excluded signature
 std::string base=g.id;int k=1;
 auto excluded=[&](const Profile&p){std::string sig=p.scene+"/"+p.shape+"/"+p.view_mode;
  return std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end();};
 if(excluded(g)){ // variant edit: shift shape deterministically
  g.shape=g.shape=="fan"?"cross":"fan";g.pan_deg=g.pan_deg>0?-30:30;g.id="beam-"+slug(g.scene+"-"+g.shape+"-"+g.view_mode);base=g.id;}
 while(find(g.id))g.id=base+"-"+std::to_string(++k);
 if(fav_only){bool any=false;for(auto&p:profiles_)if(p.favorite)any=true;
  if(!any){if(err)*err="nessun preferito come riferimento";return std::nullopt;}}
 Proposal pr;pr.profile=g;pr.purpose=std::string(purpose);
 pr.score=stats(g).score/100.0;
 pr.rationale="generato da descrizione '"+desc+"': scene "+g.scene+", shape "+g.shape+
  ", view "+g.view_mode+", qualita beams "+std::to_string(g.quality_pct)+"%";
 return pr;
}
std::string Registry::preview(const Proposal& p)const{
 auto s=stats(p.profile);auto m=render_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima fasci "<<p.profile.name<<" ["<<p.profile.scene<<"/"<<p.profile.shape<<"/"<<p.profile.view_mode
  <<"] fasci "<<p.profile.beam_count<<" cono "<<p.profile.inner_deg<<"/"<<p.profile.outer_deg
  <<" raster "<<m.checksum<<" meanLum "<<m.mean_luminance<<" maxLum "<<m.max_luminance
  <<" baseR "<<m.base_radius_m<<"m len "<<m.length_m<<"m surface "<<m.surface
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
 std::string sig=p.profile.scene+"/"+p.profile.shape+"/"+p.profile.view_mode;
 if(verdict=="reject"){if(std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)==teach_excluded_.end())
   teach_excluded_.push_back(sig);log("teach reject");return true;}
 if(verdict=="accept"){teach_excluded_.erase(std::remove(teach_excluded_.begin(),teach_excluded_.end(),sig),teach_excluded_.end());
  log("teach accept");return true;}
 if(err)*err="verdict non valido (accept|reject)";return false;
}
std::string Registry::explain(const Proposal& p)const{
 return "Explain: "+p.rationale+"; score "+std::to_string(p.score)+
  "; safety strobe<=3.0Hz, output OFF; apply scrive solo nel registry (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);
 if(p->beam_count==0){if(err)*err="stage rifiutato: nessun fascio";return false;}
 if(p->intensity_pct==0){if(err)*err="stage rifiutato: intensita zero";return false;}
 if(p->quality_pct<40){if(err)*err="stage rifiutato: qualita raster bassa";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:beam:"+p->id+":shape"+p->shape+":txOff";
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
   <<"\",\"shape\":\""<<p.shape<<"\",\"viewMode\":\""<<p.view_mode<<"\",\"description\":\""<<json_esc(p.description)
   <<"\",\"beamCount\":"<<p.beam_count<<",\"innerDeg\":"<<p.inner_deg<<",\"outerDeg\":"<<p.outer_deg
   <<",\"zoomPct\":"<<p.zoom_pct<<",\"focusPct\":"<<p.focus_pct<<",\"irisPct\":"<<p.iris_pct
   <<",\"intensityPct\":"<<p.intensity_pct<<",\"panDeg\":"<<p.pan_deg<<",\"tiltDeg\":"<<p.tilt_deg
   <<",\"colorRgb\":"<<p.color_rgb<<",\"strobeHzX10\":"<<p.strobe_hz_x10<<",\"goboId\":"<<p.gobo_id<<",\"qualityPct\":"<<p.quality_pct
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
} // namespace lumen::beamdepth

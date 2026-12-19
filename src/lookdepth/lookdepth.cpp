#include "lumen/lookdepth/lookdepth.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <sstream>
namespace lumen::lookdepth {
namespace {
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
std::string json_esc(std::string_view s){std::string o;for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}return o;}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"look":o;}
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
 if(!in_list(x.mood,{"concert","theatre","club","broadcast","corporate","worship","custom"}))return bad("mood non valido");
 if(!in_list(x.palette,{"warm","cool","amber","blue","magenta","cyan","white","rainbow","mono"}))return bad("palette non valida");
 if(!in_list(x.movement,{"static","sweep","circle","fan","chase","wave"}))return bad("movimento non valido");
 if(x.intensity_pct<0||x.intensity_pct>100)return bad("intensita 0..100");
 if(x.hue_deg<0||x.hue_deg>359)return bad("hue 0..359");
 if(x.saturation_pct<0||x.saturation_pct>100)return bad("saturazione 0..100");
 if(x.beam_count<0||x.beam_count>64)return bad("fasci 0..64");
 if(x.speed_pct<0||x.speed_pct>100)return bad("velocita 0..100");
 if(x.fade_ms<0||x.fade_ms>60000)return bad("fade 0..60000ms");
 if(x.delay_ms<0||x.delay_ms>30000)return bad("delay 0..30000ms");
 if(x.cue_x10<0||x.cue_x10>99990)return bad("cue 0..9999.0");
 if(x.fixtures_count<0||x.fixtures_count>512)return bad("fixture 0..512");
 if(x.strobe_hz_x10<0||x.strobe_hz_x10>30)return bad("strobe oltre cap sicurezza 3.0Hz");
 if(x.haze_pct<0||x.haze_pct>100)return bad("haze 0..100");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidence 0..100");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF)");
 return true;
}
Stats stats(const Profile& x){
 Stats s;s.valid=validate(x);
 s.safety_ok=s.valid&&x.strobe_hz_x10<=30;
 s.coverage=x.fixtures_count*x.beam_count;
 s.energy_pct=clampi((x.intensity_pct*6+x.speed_pct*2+x.beam_count*2+x.strobe_hz_x10*3)/10,0,100);
 s.contrast_pct=clampi(x.saturation_pct*7/10+std::abs(x.intensity_pct-50)/2,0,100);
 s.total_time_ms=x.fade_ms+x.delay_ms;
 int w=0;
 if(x.fixtures_count==0)w++;
 if(x.intensity_pct==0)w++;
 if(x.confidence_pct<40)w++;
 if(x.description.empty())w++;
 if(x.movement!="static"&&x.beam_count==0)w++;
 if(x.haze_pct>0&&x.beam_count==0)w++;
 if(x.fade_ms>10000)w++;
 if(x.strobe_hz_x10>=30)w++;
 s.warnings=w;
 s.score=clampi((x.confidence_pct*5+s.contrast_pct*2+(x.fixtures_count>0?100:0)*2+(100-w*12))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.fixtures_count>0&&x.intensity_pct>0&&x.confidence_pct>=40;
 s.state=!s.valid?"blocked":s.stageable&&w<=2?"ready":"review";
 return s;
}
Profile generate(std::string_view description,std::string_view purpose){
 Profile p;std::string t=lower(description);int signals=0;
 p.description=std::string(description);
 p.mood=in_list(purpose,{"concert","theatre","club","broadcast","corporate","worship","custom"})?std::string(purpose):"custom";
 struct Kw{const char* word;const char* mood;};
 for(auto k:std::vector<Kw>{{"concerto","concert"},{"concert","concert"},{"teatro","theatre"},{"theatre","theatre"},{"theater","theatre"},
   {"club","club"},{"discoteca","club"},{"tv","broadcast"},{"broadcast","broadcast"},{"azienda","corporate"},{"corporate","corporate"},
   {"chiesa","worship"},{"worship","worship"},{"matrimonio","corporate"},{"wedding","corporate"}})
  if(has(t,k.word)){p.mood=k.mood;signals++;break;}
 struct Col{const char* word;const char* pal;int hue;int sat;};
 bool colored=false;
 for(auto c:std::vector<Col>{{"ambra","amber",38,85},{"amber","amber",38,85},{"blu","blue",225,90},{"blue","blue",225,90},
   {"magenta","magenta",305,90},{"viola","magenta",275,85},{"purple","magenta",275,85},{"ciano","cyan",190,85},{"cyan","cyan",190,85},
   {"rosso","warm",0,95},{"red","warm",0,95},{"verde","cool",130,80},{"green","cool",130,80},{"giallo","warm",55,90},{"yellow","warm",55,90},
   {"bianco","white",45,8},{"white","white",45,8},{"arcobaleno","rainbow",180,90},{"rainbow","rainbow",180,90},
   {"caldo","warm",35,70},{"warm","warm",35,70},{"freddo","cool",210,60},{"cool","cool",210,60},
   {"rosa","magenta",330,70},{"pink","magenta",330,70},{"arancio","amber",25,90},{"orange","amber",25,90}})
  if(has(t,c.word)){p.palette=c.pal;p.hue_deg=c.hue;p.saturation_pct=c.sat;colored=true;signals++;break;}
 if(!colored){ // mood defaults
  if(p.mood=="theatre"){p.palette="amber";p.hue_deg=38;p.saturation_pct=55;}
  else if(p.mood=="club"){p.palette="magenta";p.hue_deg=305;p.saturation_pct=90;}
  else if(p.mood=="broadcast"){p.palette="white";p.hue_deg=45;p.saturation_pct=10;}
  else if(p.mood=="worship"){p.palette="warm";p.hue_deg=42;p.saturation_pct=45;}
  else if(p.mood=="corporate"){p.palette="cool";p.hue_deg=210;p.saturation_pct=40;}}
 for(auto m:std::vector<std::pair<const char*,const char*>>{{"statico","static"},{"static","static"},{"spazzata","sweep"},{"sweep","sweep"},
   {"cerchio","circle"},{"circle","circle"},{"ventaglio","fan"},{"fan","fan"},{"inseguimento","chase"},{"chase","chase"},
   {"onda","wave"},{"wave","wave"},{"movimento","sweep"},{"moving","sweep"}})
  if(has(t,m.first)){p.movement=m.second;signals++;break;}
 if(p.movement=="static"&&p.mood=="club")p.movement="chase";
 // energy words
 if(has(t,"esplosiv")||has(t,"explosive")||has(t,"energia")||has(t,"energy")||has(t,"forte")||has(t,"punch")){
  p.intensity_pct=95;p.speed_pct=80;signals++;}
 else if(has(t,"delicat")||has(t,"soft")||has(t,"morbido")||has(t,"intimo")||has(t,"intimate")){
  p.intensity_pct=45;p.speed_pct=15;p.fade_ms=4000;signals++;}
 else if(has(t,"drammatic")||has(t,"dramatic")){p.intensity_pct=80;p.saturation_pct=std::max(p.saturation_pct,80);signals++;}
 if(has(t,"strobe")||has(t,"strobo")){p.strobe_hz_x10=20;signals++;}
 if(has(t,"fumo")||has(t,"haze")||has(t,"nebbia")){p.haze_pct=60;signals++;}
 if(has(t,"senza fumo")||has(t,"no haze"))p.haze_pct=0;
 double v=0;
 if(num_near(t,{"%","percent","intensita","intensity"},v)){p.intensity_pct=clampi((int)std::lround(v),0,100);signals++;}
 if(num_near(t,{"secondi","seconds","sec","fade","dissolvenza"},v)&&v>0&&v<=60){p.fade_ms=clampi((int)std::lround(v*1000),0,60000);signals++;}
 if(num_near(t,{"cue","scena"},v)&&v>=0&&v<=9999){p.cue_x10=clampi((int)std::lround(v*10),0,99990);signals++;}
 if(num_near(t,{"fixture","proiettori","fari","luci"},v)&&v>=0&&v<=512){p.fixtures_count=(int)v;signals++;}
 if(num_near(t,{"fasci","beams","beam"},v)&&v>=0&&v<=64){p.beam_count=(int)v;signals++;}
 if(num_near(t,{"hz"},v)){p.strobe_hz_x10=clampi((int)std::lround(v*10),0,30);signals++;}
 p.confidence_pct=clampi(25+signals*13,0,98);
 p.id="look-"+slug(p.mood+"-"+p.palette+"-"+p.movement);
 p.name=p.mood+" "+p.palette+" "+p.movement;
 p.tags={p.mood,p.palette};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto ambra calda, spazzata lenta, fade 3 secondi, cue 1, 24 fixture","concert"));
 profiles_.back().id="look-concert-amber";profiles_.back().name="Concert Amber Sweep";profiles_.back().favorite=true;
 add(generate("club magenta inseguimento forte con fumo strobe, cue 12.5, 32 fixture","club"));
 profiles_.back().id="look-club-magenta";profiles_.back().name="Club Magenta Chase";
 add(generate("teatro delicato bianco caldo statico, fade 5 secondi, cue 3, 16 fixture","theatre"));
 profiles_.back().id="look-theatre-soft";profiles_.back().name="Theatre Soft White";profiles_.back().locked=true;
 add(generate("broadcast bianco pulito statico 80%, cue 1, 20 fixture","broadcast"));
 profiles_.back().id="look-broadcast-clean";profiles_.back().name="Broadcast Clean";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert";templates_.back().locked=false;
 log("init 4 look generati da descrizione");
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
  else if(op=="intensity")c.intensity_pct=clampi(c.intensity_pct+num,0,100);
  else if(op=="hue")c.hue_deg=((c.hue_deg+num)%360+360)%360;
  else if(op=="saturation")c.saturation_pct=clampi(c.saturation_pct+num,0,100);
  else if(op=="beams")c.beam_count=clampi(c.beam_count+num,0,64);
  else if(op=="speed")c.speed_pct=clampi(c.speed_pct+num,0,100);
  else if(op=="fade")c.fade_ms=clampi(c.fade_ms+num,0,60000);
  else if(op=="delay")c.delay_ms=clampi(c.delay_ms+num,0,30000);
  else if(op=="cue")c.cue_x10=clampi(c.cue_x10+num,0,99990);
  else if(op=="fixtures")c.fixtures_count=clampi(c.fixtures_count+num,0,512);
  else if(op=="strobe")c.strobe_hz_x10=clampi(c.strobe_hz_x10+num,0,30);
  else if(op=="haze")c.haze_pct=clampi(c.haze_pct+num,0,100);
  else if(op=="mood")c.mood=std::string(arg);
  else if(op=="palette")c.palette=std::string(arg);
  else if(op=="movement")c.movement=std::string(arg);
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
  if(!t.empty()&&lower(p.id+" "+p.name+" "+p.mood+" "+p.palette+" "+p.movement+" "+p.description+" "+p.note).find(t)==std::string::npos)continue;
  o.push_back(p);}
 auto key=[&](const Profile&p)->double{switch(sort_idx){case 1:return p.intensity_pct;case 2:return p.hue_deg;
  case 3:return p.cue_x10;case 4:return p.confidence_pct;case 5:return p.fixtures_count;case 6:return stats(p).score;default:return 0;}};
 if(sort_idx==0){if(desc)std::reverse(o.begin(),o.end());return o;}  // registry order
 std::stable_sort(o.begin(),o.end(),[&](const Profile&a,const Profile&b){
  if(sort_idx==7)return desc?lower(a.name)>lower(b.name):lower(a.name)<lower(b.name);
  return desc?key(a)>key(b):key(a)<key(b);});
 return o;
}
std::vector<std::string> Registry::diagnostics()const{
 std::vector<std::string> o;
 if(profiles_.empty())o.push_back("registry vuoto: nessun look generato");
 std::map<std::string,int> names,cues;
 for(auto&p:profiles_){names[lower(p.name)]++;cues[p.mood+"/"+std::to_string(p.cue_x10)]++;
  if(p.fixtures_count==0)o.push_back(p.id+": nessuna fixture nel look");
  if(p.intensity_pct==0)o.push_back(p.id+": intensita zero (blackout non dichiarato)");
  if(p.confidence_pct<40)o.push_back(p.id+": confidence parser bassa, rivedere descrizione");
  if(p.description.empty())o.push_back(p.id+": descrizione sorgente assente");
  if(p.movement!="static"&&p.beam_count==0)o.push_back(p.id+": movimento senza fasci");
  if(p.haze_pct>0&&p.beam_count==0)o.push_back(p.id+": haze senza fasci visibili");
  if(p.fade_ms>10000)o.push_back(p.id+": fade oltre 10s");
  if(p.strobe_hz_x10>=30)o.push_back(p.id+": strobe al cap sicurezza 3.0Hz");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:cues)if(c>1)o.push_back("cue duplicata stesso mood: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,mood,palette,movement,intensity,hue,saturation,beams,speed,fade_ms,cue,fixtures,strobe_hz_x10,haze,confidence,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.mood<<","<<p.palette<<","<<p.movement<<","<<p.intensity_pct<<","<<p.hue_deg<<","<<p.saturation_pct<<","<<p.beam_count<<","<<p.speed_pct<<","<<p.fade_ms<<","<<(p.cue_x10/10)<<"."<<(p.cue_x10%10)<<","<<p.fixtures_count<<","<<p.strobe_hz_x10<<","<<p.haze_pct<<","<<p.confidence_pct<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Look/cue generati da descrizione (M14.03, TX OFF)\n\n| id | name | mood | palette | cue | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.mood<<" | "<<p.palette<<" | "<<(p.cue_x10/10)<<"."<<(p.cue_x10%10)<<" | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Look/cue da descrizione: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.mood<<"/"<<p.palette<<"/"<<p.movement<<"] cue "<<(p.cue_x10/10)<<"."<<(p.cue_x10%10)<<" grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.mood<<"|"<<p.palette<<"|"<<p.movement
  <<"|"<<p.intensity_pct<<"|"<<p.hue_deg<<"|"<<p.saturation_pct<<"|"<<p.beam_count<<"|"<<p.speed_pct
  <<"|"<<p.fade_ms<<"|"<<p.delay_ms<<"|"<<p.cue_x10<<"|"<<p.fixtures_count<<"|"<<p.strobe_hz_x10
  <<"|"<<p.haze_pct<<"|"<<p.confidence_pct<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:23u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.mood=t[3];p.palette=t[4];p.movement=t[5];
  p.intensity_pct=std::stoi(t[6]);p.hue_deg=std::stoi(t[7]);p.saturation_pct=std::stoi(t[8]);
  p.beam_count=std::stoi(t[9]);p.speed_pct=std::stoi(t[10]);p.fade_ms=std::stoi(t[11]);
  if(v1){p.delay_ms=0;p.cue_x10=10;p.fixtures_count=12;p.strobe_hz_x10=0;p.haze_pct=30;p.confidence_pct=50;p.output_enabled=0;}
  else{p.delay_ms=std::stoi(t[12]);p.cue_x10=std::stoi(t[13]);p.fixtures_count=std::stoi(t[14]);
   p.strobe_hz_x10=std::stoi(t[15]);p.haze_pct=std::stoi(t[16]);p.confidence_pct=std::stoi(t[17]);
   p.output_enabled=std::stoi(t[18]);p.description=unesc(t[19]);
   p.tags=t[20].empty()?std::vector<std::string>{}:split_raw(t[20],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[21]);p.locked=t[22]=="1";if(t.size()>23)p.favorite=t[23]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-LOOKDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-LOOKDEPTH-2"&&lines[0]!="LUMEN-LOOKDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-LOOKDEPTH-1";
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
 std::ostringstream o;o<<"lookdepth: "<<profiles_.size()<<" look, "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.mood<<"/"<<p.palette<<" cue "<<(p.cue_x10/10)<<"."<<(p.cue_x10%10)
  <<" conf "<<p.confidence_pct<<" grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string desc=std::string(purpose)+" "+std::string(tags);
 if(energy>=75)desc+=" energia forte";
 else if(energy>0&&energy<=30)desc+=" delicato soft";
 Profile g=generate(desc,purpose);
 // unique id not colliding / not teach-excluded signature
 std::string base=g.id;int k=1;
 auto excluded=[&](const Profile&p){std::string sig=p.mood+"/"+p.palette+"/"+p.movement;
  return std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end();};
 if(excluded(g)){ // variant edit: shift palette deterministically
  g.palette=g.palette=="warm"?"cool":"warm";g.hue_deg=(g.hue_deg+140)%360;g.id="look-"+slug(g.mood+"-"+g.palette+"-"+g.movement);}
 while(find(g.id))g.id=base+"-"+std::to_string(++k);
 if(fav_only){bool any=false;for(auto&p:profiles_)if(p.favorite)any=true;
  if(!any){if(err)*err="nessun preferito come riferimento";return std::nullopt;}}
 Proposal pr;pr.profile=g;pr.purpose=std::string(purpose);
 pr.score=stats(g).score/100.0;
 pr.rationale="generato da descrizione '"+desc+"': mood "+g.mood+", palette "+g.palette+
  ", movimento "+g.movement+", confidence "+std::to_string(g.confidence_pct)+"%";
 return pr;
}
std::string Registry::preview(const Proposal& p)const{
 auto s=stats(p.profile);std::ostringstream o;
 o<<"Anteprima look "<<p.profile.name<<" ["<<p.profile.mood<<"/"<<p.profile.palette<<"/"<<p.profile.movement
  <<"] cue "<<(p.profile.cue_x10/10)<<"."<<(p.profile.cue_x10%10)<<" intensita "<<p.profile.intensity_pct
  <<"% fade "<<p.profile.fade_ms<<"ms grade "<<s.grade<<" "<<s.state<<" (registry only, TX OFF)";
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
 std::string sig=p.profile.mood+"/"+p.profile.palette+"/"+p.profile.movement;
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
 if(p->fixtures_count==0){if(err)*err="stage rifiutato: nessuna fixture";return false;}
 if(p->intensity_pct==0){if(err)*err="stage rifiutato: intensita zero";return false;}
 if(p->confidence_pct<40){if(err)*err="stage rifiutato: confidence bassa";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:look:"+p->id+":cue"+std::to_string(p->cue_x10)+":txOff";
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
  o<<"{\"id\":\""<<json_esc(p.id)<<"\",\"name\":\""<<json_esc(p.name)<<"\",\"mood\":\""<<p.mood
   <<"\",\"palette\":\""<<p.palette<<"\",\"movement\":\""<<p.movement<<"\",\"description\":\""<<json_esc(p.description)
   <<"\",\"intensityPct\":"<<p.intensity_pct<<",\"hueDeg\":"<<p.hue_deg<<",\"saturationPct\":"<<p.saturation_pct
   <<",\"beamCount\":"<<p.beam_count<<",\"speedPct\":"<<p.speed_pct<<",\"fadeMs\":"<<p.fade_ms
   <<",\"delayMs\":"<<p.delay_ms<<",\"cueX10\":"<<p.cue_x10<<",\"fixturesCount\":"<<p.fixtures_count
   <<",\"strobeHzX10\":"<<p.strobe_hz_x10<<",\"hazePct\":"<<p.haze_pct<<",\"confidencePct\":"<<p.confidence_pct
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
} // namespace lumen::lookdepth

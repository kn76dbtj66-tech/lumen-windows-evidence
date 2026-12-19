#include "lumen/trussdepth/trussdepth.hpp"
#include "lumen/stage5/truss.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::trussdepth {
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
bool kind_ok(std::string_view k){return k=="box"||k=="goalpost"||k=="circle"
 ||k=="straight"||k=="u"||k=="t"||k=="arc"||k=="ladder";}
std::string line_of(const Profile&x){std::ostringstream o;
 o<<"profile "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.kind)<<' '<<x.width_mm
  <<' '<<x.depth_mm<<' '<<x.trim_mm<<' '<<x.section_mm<<' '<<x.mass_per_m_x10
  <<' '<<x.payload_kg<<' '<<x.motors<<' '<<x.max_span_mm<<' '<<x.arc_segments
  <<' '<<x.rung_mm<<' '<<x.ceiling_mm<<' '<<(x.locked?1:0)<<' '<<(x.favorite?1:0)
  <<' '<<esc(tags_str(x))<<' '<<esc(x.note);return o.str();}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?9u:19u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.kind=unesc(t[i++]);
 x.width_mm=std::stoi(t[i++]);x.depth_mm=std::stoi(t[i++]);
 x.trim_mm=std::stoi(t[i++]);x.section_mm=std::stoi(t[i++]);
 x.mass_per_m_x10=std::stoi(t[i++]);
 if(!v1){x.payload_kg=std::stoi(t[i++]);x.motors=std::stoi(t[i++]);
  x.max_span_mm=std::stoi(t[i++]);x.arc_segments=std::stoi(t[i++]);
  x.rung_mm=std::stoi(t[i++]);x.ceiling_mm=std::stoi(t[i++]);
  x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
  auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
  x.note=unesc(t[i++]);}
 return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.kind+"|"
 +std::to_string(x.width_mm)+"|"+std::to_string(x.depth_mm)
 +"|"+std::to_string(x.trim_mm)+"|"+std::to_string(x.payload_kg);}
stage5::TrussLayoutParams params_of(const Profile&x){
 stage5::TrussLayoutParams p;
 p.kind=x.kind=="goalpost"?stage5::TrussLayoutKind::Goalpost
       :x.kind=="straight"?stage5::TrussLayoutKind::Straight
       :x.kind=="u"?stage5::TrussLayoutKind::UShape
       :x.kind=="t"?stage5::TrussLayoutKind::TShape
       :x.kind=="arc"||x.kind=="circle"?stage5::TrussLayoutKind::Arc
       :x.kind=="ladder"?stage5::TrussLayoutKind::Ladder
                        :stage5::TrussLayoutKind::Box;
 p.widthM=x.width_mm/1000.0;
 // circle = semicircle approximation: sagitta forced to width/2.
 p.depthM=x.kind=="circle"?x.width_mm/2000.0:x.depth_mm/1000.0;
 p.trimHeightM=x.trim_mm/1000.0;
 p.sectionM=x.section_mm/1000.0;
 p.massPerMetreKg=x.mass_per_m_x10/10.0;
 p.maxUnsupportedSpanM=x.max_span_mm/1000.0;
 p.motorsPerRun=x.motors;
 p.arcSegments=x.arc_segments;
 p.rungSpacingM=x.rung_mm/1000.0;
 return p;}
} // namespace
Stats stats(const Profile&x){
 // Memoized: stage5 layout build is the hot path (search sort,
 // state_json, diagnostics, report all ask per profile). Key covers
 // every field stats depends on; bounded, cleared when full.
 static std::unordered_map<std::string,Stats> cache;
 std::string key=x.kind+"|"+std::to_string(x.width_mm)+"|"
  +std::to_string(x.depth_mm)+"|"+std::to_string(x.trim_mm)+"|"
  +std::to_string(x.section_mm)+"|"+std::to_string(x.mass_per_m_x10)
  +"|"+std::to_string(x.payload_kg)+"|"+std::to_string(x.motors)
  +"|"+std::to_string(x.max_span_mm)+"|"+std::to_string(x.arc_segments)
  +"|"+std::to_string(x.rung_mm)+"|"+std::to_string(x.ceiling_mm);
 auto hit=cache.find(key);if(hit!=cache.end())return hit->second;
 Stats s;
 auto layout=stage5::buildTrussLayout(params_of(x),x.name);
 if(!layout){s.grade="F";return s;}
 s.length_m=layout->totalRunLengthM;
 s.truss_kg=layout->trussMassKg;
 s.hardware_kg=layout->hardwareMassKg;
 s.total_kg=layout->totalMassKg+x.payload_kg;
 s.runs=(int)layout->runs.size();
 s.pieces=layout->pieceCount;
 s.corners=layout->cornerCount;
 s.motors=layout->motorCount;
 s.warnings=(int)layout->warnings.size();
 s.per_motor_kg=s.motors>0?s.total_kg/s.motors:0;
 s.footprint_m2=std::max(0.0,(layout->bounds.max.x-layout->bounds.min.x)
                            *(layout->bounds.max.z-layout->bounds.min.z));
 for(auto&r:layout->runs)s.max_remainder_m=std::max(s.max_remainder_m,r.remainderM);
 s.custom_piece=s.max_remainder_m>0.01;
 s.ceiling_over=x.ceiling_mm>0
   &&x.trim_mm+x.section_mm/2>x.ceiling_mm;
 s.heavy_motor=s.motors>0&&s.per_motor_kg>1000.0;  // planning hint only
 std::ostringstream bom;bool first=true;
 for(auto&b:layout->billOfMaterials()){if(!first)bom<<", ";first=false;
  bom<<b.item<<" x"<<b.quantity;}
 s.bom=bom.str();
 double sc=100;
 if(s.ceiling_over)sc-=45;
 if(s.custom_piece)sc-=12;
 if(s.heavy_motor)sc-=18;
 else if(s.motors>0&&s.per_motor_kg>750)sc-=8;
 sc-=std::min(20,s.warnings*4);
 if((x.kind=="box"||x.kind=="u"||x.kind=="ladder")&&x.depth_mm<1000)sc-=15;
 if(x.payload_kg>0&&x.payload_kg>s.truss_kg*2)sc-=8;
 if(s.motors==1&&x.kind!="goalpost")sc-=10;
 s.score=int(std::clamp(std::lround(sc),0L,100L));
 s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,s);
 return s;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!kind_ok(x.kind))return fail(e,"kind sconosciuto (box/goalpost/circle/straight/u/t/arc/ladder)");
 if(x.width_mm<1000||x.width_mm>60000)return fail(e,"larghezza fuori range 1..60m");
 if(x.depth_mm<0||x.depth_mm>40000)return fail(e,"profondita fuori range 0..40m");
 if(x.trim_mm<1000||x.trim_mm>20000)return fail(e,"trim fuori range 1..20m");
 if(x.section_mm<100||x.section_mm>1000)return fail(e,"sezione fuori range 100..1000mm");
 if(x.mass_per_m_x10<10||x.mass_per_m_x10>500)return fail(e,"massa/m fuori range 1..50kg");
 if(x.payload_kg<0||x.payload_kg>10000)return fail(e,"payload fuori range 0..10000kg");
 if(x.motors<0||x.motors>32)return fail(e,"motori fuori range 0(auto)..32");
 if(x.max_span_mm<1000||x.max_span_mm>30000)return fail(e,"span hint fuori range 1..30m");
 if(x.arc_segments<3||x.arc_segments>36)return fail(e,"segmenti arco fuori range 3..36");
 if(x.rung_mm<500||x.rung_mm>5000)return fail(e,"passo rung fuori range 0.5..5m");
 if(x.ceiling_mm!=0&&(x.ceiling_mm<2000||x.ceiling_mm>30000))
  return fail(e,"soffitto 0(ignoto) o 2..30m");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="truss-box12";a.name="Box 12x8 concerto";a.kind="box";
 a.width_mm=12000;a.depth_mm=8000;a.trim_mm=7000;a.payload_kg=600;
 a.favorite=true;a.tags={"concert","box"};a.note="seed etichettato demo, planning only";
 Profile b;b.id="truss-goal10";b.name="Goalpost 10m teatro";b.kind="goalpost";
 b.width_mm=10000;b.depth_mm=0;b.trim_mm=6000;b.payload_kg=250;
 b.tags={"theatre","goalpost"};
 Profile c;c.id="truss-circle9";c.name="Circle 9m club";c.kind="circle";
 c.width_mm=9000;c.depth_mm=4500;c.trim_mm=5500;c.payload_kg=300;
 c.arc_segments=16;c.tags={"club","circle"};
 profiles_={a,b,c};
 Profile t=a;t.id="tpl-concert";t.name="Concert box";templates_.push_back(t);
 t=b;t.id="tpl-theatre";t.name="Theatre goalpost";templates_.push_back(t);
 t=c;t.id="tpl-club";t.name="Club circle";templates_.push_back(t);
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
  else if(op=="width"){int v=std::clamp(q->width_mm+num,1000,60000);
      ok=v!=q->width_mm;q->width_mm=v;}
  else if(op=="depth"){int v=std::clamp(q->depth_mm+num,0,40000);
      ok=v!=q->depth_mm;q->depth_mm=v;}
  else if(op=="trim"){int v=std::clamp(q->trim_mm+num,1000,20000);
      ok=v!=q->trim_mm;q->trim_mm=v;}
  else if(op=="payload"){int v=std::clamp(q->payload_kg+num,0,10000);
      ok=v!=q->payload_kg;q->payload_kg=v;}
  else if(op=="motors"){int v=std::clamp(q->motors+num,0,32);
      ok=v!=q->motors;q->motors=v;}
  else if(op=="kind"){ok=kind_ok(arg)&&q->kind!=arg;
      if(ok)q->kind=std::string(arg);}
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
   std::string hay=lower(x.id+" "+x.name+" "+x.kind+" "+tags_str(x)+" "
                         +x.note+" "+std::to_string(x.width_mm/1000));
   if(hay.find(needle)==std::string::npos)continue;}
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].width_mm;break;case 2:k=st.total_kg;break;
    case 3:k=st.score;break;case 4:k=st.motors;break;
    case 5:k=st.length_m;break;default:k=0;}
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
  if(s.ceiling_over)o.push_back(x.id+": trim+sezione oltre soffitto dichiarato");
  if(s.custom_piece)o.push_back(x.id+": resto stock, pezzo custom necessario (planning)");
  if(s.heavy_motor)o.push_back(x.id+": carico nominale/motore >1000kg (hint, non verifica strutturale)");
  if(s.warnings>0)o.push_back(x.id+": "+std::to_string(s.warnings)
                               +" warning layout stage5 (planning)");
  if((x.kind=="box"||x.kind=="u"||x.kind=="ladder")&&x.depth_mm<1000)
   o.push_back(x.id+": profondita <1m per kind "+x.kind);
  if(x.payload_kg>0&&x.payload_kg>s.truss_kg*2)
   o.push_back(x.id+": payload nominale >2x massa truss");
  if(s.motors==1&&x.kind!="goalpost")o.push_back(x.id+": un solo motore (hint)");
  if(x.ceiling_mm==0)o.push_back(x.id+": soffitto ignoto (0)");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,kind,width_m,depth_m,trim_m,runs,pieces,corners,motors,length_m,truss_kg,payload_kg,total_kg,per_motor_kg,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | kind | WxD m | trim m | motors | total kg | grade |\n|---|---|---|---|---|---|---|---|\n";
 else o<<"TRUSS BUILDER REPORT (registry, intent only, PLANNING ONLY "
         "not structural engineering, TX OFF)\n";
 for(auto&x:profiles_){auto s=stats(x);char buf[1024];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%.2f,%.2f,%.2f,%d,%d,%d,%d,%.2f,%.1f,%d,%.1f,%.1f,%d,%s,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.kind.c_str(),x.width_mm/1000.0,
   x.depth_mm/1000.0,x.trim_mm/1000.0,s.runs,s.pieces,s.corners,s.motors,
   s.length_m,s.truss_kg,x.payload_kg,s.total_kg,s.per_motor_kg,s.score,
   s.grade.c_str(),x.locked?1:0,x.favorite?1:0,tags_str(x).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %.1fx%.1f | %.1f | %d | %.0f | %s |\n",
   x.id.c_str(),x.name.c_str(),x.kind.c_str(),x.width_mm/1000.0,
   x.depth_mm/1000.0,x.trim_mm/1000.0,s.motors,s.total_kg,s.grade.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s kind=%s %.1fx%.1fm trim=%.1fm runs=%d pieces=%d corners=%d motors=%d len=%.1fm truss=%.0fkg payload=%dkg total=%.0fkg per-motor=%.0fkg score=%d%s bom=[%s]%s%s\n",
   x.id.c_str(),x.name.c_str(),x.kind.c_str(),x.width_mm/1000.0,
   x.depth_mm/1000.0,x.trim_mm/1000.0,s.runs,s.pieces,s.corners,s.motors,
   s.length_m,s.truss_kg,x.payload_kg,s.total_kg,s.per_motor_kg,s.score,
   s.grade.c_str(),s.bom.c_str(),x.locked?" locked":"",
   s.ceiling_over?" CEILING-OVER":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-TRUSS-2\n";
 o<<"safety txOff=1 intentOnly=1 planningOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-TRUSS-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-TRUSS-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-TRUSS-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-TRUSS-2"))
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
  <<" planningOnly=1 txOff=1";
 for(auto&x:profiles_){auto s=stats(x);
  o<<"\n"<<x.id<<" kind "<<x.kind<<" "<<x.width_mm/1000.0<<"x"
   <<x.depth_mm/1000.0<<"m trim "<<x.trim_mm/1000.0<<"m motors "<<s.motors
   <<" total "<<s.total_kg<<"kg grade "<<s.grade
   <<(s.ceiling_over?" ceiling-over":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*kind;int width,depth,trim,payload,arc;};
 static const Base bases[]={
  {"concert","box",12000,8000,7000,600,12},
  {"theatre","goalpost",10000,0,6000,250,12},
  {"club","circle",9000,4500,5500,300,16},
  {"broadcast","box",14000,9000,8000,800,12},
  {"corporate","straight",8000,0,5000,200,12},
  {"worship","u",11000,6000,6500,350,12},
  {"custom","box",12000,8000,7000,400,12}};
 const Base* bs=&bases[6];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" truss";x.kind=bs->kind;
  x.width_mm=std::clamp(bs->width+variant*500,1000,60000);
  x.depth_mm=std::clamp(bs->depth+(bs->depth?variant*250:0),0,40000);
  x.trim_mm=bs->trim;
  x.payload_kg=std::clamp(bs->payload+energy*2,0,10000);
  x.arc_segments=bs->arc;
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.note="proposta AI deterministica, planning only da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&t:x.tags)if(std::find(q.tags.begin(),q.tags.end(),t)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(s.ceiling_over)score-=25;
  if(s.custom_piece)score-=6;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "kind/dimensioni scopo + tag preferiti + fit BOM/motori planning"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.ceiling_over?" ceiling-over":"")
  <<" kind "<<p.profile.kind<<" "<<p.profile.width_mm/1000.0<<"x"
  <<p.profile.depth_mm/1000.0<<"m trim "<<p.profile.trim_mm/1000.0
  <<"m runs "<<s.runs<<" pieces "<<s.pieces<<" motors "<<s.motors
  <<" total "<<s.total_kg<<"kg grade "<<s.grade
  <<" bom ["<<s.bom<<"] score "<<p.score<<" planningOnly=1 txOff=1";return o.str();}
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
  <<" envelope=width 1..60m, trim 1..20m, masse nominali planning only "
    "(non verifica strutturale), intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 if(stats(*q).ceiling_over)
  return fail(e,"trim oltre soffitto dichiarato: intent rifiutato");
 staged_=std::string(id);log("stage-intent");return true;}
bool Registry::request_output(bool on,std::string*e)const{
 if(on)return fail(e,"output bloccato: demo mode, TX OFF (interlock)");
 return true;}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{std::ostringstream o;
 auto rows=search(text,sort_idx,desc,tag,fav,locked);
 o<<"{\"txOff\":true,\"planningOnly\":true,\"count\":"<<profiles_.size()
  <<",\"shown\":"<<rows.size()
  <<",\"staged\":\""<<jesc(staged_)<<"\",\"profiles\":[";
 for(size_t i=0;i<rows.size();i++){auto&x=rows[i];auto s=stats(x);
  if(i)o<<',';
  o<<"{\"id\":\""<<jesc(x.id)<<"\",\"name\":\""<<jesc(x.name)<<"\",\"kind\":\""
   <<jesc(x.kind)<<"\",\"widthMm\":"<<x.width_mm
   <<",\"depthMm\":"<<x.depth_mm<<",\"trimMm\":"<<x.trim_mm
   <<",\"sectionMm\":"<<x.section_mm
   <<",\"massPerMX10\":"<<x.mass_per_m_x10
   <<",\"payloadKg\":"<<x.payload_kg<<",\"motorsSet\":"<<x.motors
   <<",\"maxSpanMm\":"<<x.max_span_mm
   <<",\"arcSegments\":"<<x.arc_segments<<",\"rungMm\":"<<x.rung_mm
   <<",\"ceilingMm\":"<<x.ceiling_mm
   <<",\"locked\":"<<(x.locked?"true":"false")
   <<",\"favorite\":"<<(x.favorite?"true":"false")<<",\"note\":\""<<jesc(x.note)
   <<"\",\"tags\":[";
  for(size_t k=0;k<x.tags.size();k++){if(k)o<<',';o<<'"'<<jesc(x.tags[k])<<'"';}
  o<<"],\"lengthM\":"<<s.length_m<<",\"runs\":"<<s.runs
   <<",\"pieces\":"<<s.pieces<<",\"corners\":"<<s.corners
   <<",\"motors\":"<<s.motors<<",\"trussKg\":"<<s.truss_kg
   <<",\"hardwareKg\":"<<s.hardware_kg<<",\"totalKg\":"<<s.total_kg
   <<",\"perMotorKg\":"<<s.per_motor_kg
   <<",\"footprintM2\":"<<s.footprint_m2
   <<",\"warnings\":"<<s.warnings<<",\"score\":"<<s.score
   <<",\"grade\":\""<<s.grade<<"\",\"bom\":\""<<jesc(s.bom)<<"\""
   <<",\"ceilingOver\":"<<(s.ceiling_over?"true":"false")
   <<",\"customPiece\":"<<(s.custom_piece?"true":"false")<<"}";}
 o<<"],\"templates\":[";
 for(size_t i=0;i<templates_.size();i++){if(i)o<<',';
  o<<"{\"id\":\""<<jesc(templates_[i].id)<<"\",\"name\":\""<<jesc(templates_[i].name)<<"\"}";}
 o<<"],\"savedSearches\":[";
 for(size_t i=0;i<saved_.size();i++){if(i)o<<',';o<<'"'<<jesc(saved_[i].first)<<'"';}
 o<<"],\"diagnostics\":[";
 auto d=diagnostics();for(size_t i=0;i<d.size();i++){if(i)o<<',';o<<'"'<<jesc(d[i])<<'"';}
 o<<"],\"audit\":[";
 size_t start=audit_.size()>8?audit_.size()-8:0;
 for(size_t i=start;i<audit_.size();i++){if(i>start)o<<',';o<<'"'<<jesc(audit_[i])<<'"';}
 o<<"]}";return o.str();}
} // namespace lumen::trussdepth

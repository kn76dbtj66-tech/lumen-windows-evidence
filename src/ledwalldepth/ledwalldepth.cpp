#include "lumen/ledwalldepth/ledwalldepth.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
namespace lumen::ledwalldepth {
namespace {
std::string lower(std::string s){for(char&c:s)c=char(std::tolower((unsigned char)c));return s;}
bool has(std::string_view h,std::string_view n){return lower(std::string(h)).find(lower(std::string(n)))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;char b[4];for(unsigned char c:s){
 if(std::isalnum(c)||c=='-'||c=='_'||c=='.')o+=char(c);
 
 else{std::snprintf(b,sizeof b,"%%%02X",c);o+=b;}}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){
 if(s[i]=='%'&&i+2<s.size()){o+=char(std::stoi(std::string(s.substr(i+1,2)),nullptr,16));
 i+=2;
 }
 else o+=s[i];}return o;}
std::vector<std::string> split(std::string_view s,char d){std::vector<std::string>o;size_t a=0;
 while(true){size_t p=s.find(d,a);
 o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));
 
 if(p==std::string_view::npos)break;
 a=p+1;
 }return o;
 }
std::string jesc(std::string_view s){std::string o;for(char c:s){if(c=='"'||c=='\\'){o+='\\';o+=c;}
 else if(c=='\n')o+="\\n";else o+=c;}return o;}
std::string tags_str(const Wall&w){std::string o;for(size_t i=0;i<w.tags.size();i++){if(i)o+=",";o+=w.tags[i];}return o;}
bool fail(std::string*e,const char*m){if(e)*e=m;return false;}
std::string wall_line(const Wall&w){
 std::ostringstream o;o<<"wall "<<esc(w.id)<<' '<<esc(w.name)<<' '<<w.cols<<' '<<w.rows<<' '
  <<w.panel_w<<' '<<w.panel_h<<' '<<w.pitch_x100<<' '<<esc(w.processor)<<' '<<w.ports<<' '
  <<w.port_cap_px<<' '<<w.brightness<<' '<<w.refresh<<' '<<w.bit_depth<<' '
  <<(w.serpentine?1:0)<<' '<<(w.locked?1:0)<<' '<<(w.favorite?1:0)<<' '
  <<esc(tags_str(w))<<' '<<esc(w.note);return o.str();}
bool parse_wall(const std::vector<std::string>&t,Wall&w,bool v1){
 try{size_t i=1;w.id=unesc(t[i++]);w.name=unesc(t[i++]);w.cols=std::stoi(t[i++]);
 w.rows=std::stoi(t[i++]);w.panel_w=std::stoi(t[i++]);w.panel_h=std::stoi(t[i++]);
 w.pitch_x100=std::stoi(t[i++]);w.processor=unesc(t[i++]);w.ports=std::stoi(t[i++]);
 w.port_cap_px=std::stoi(t[i++]);w.brightness=std::stoi(t[i++]);w.refresh=std::stoi(t[i++]);
 w.bit_depth=std::stoi(t[i++]);w.serpentine=t[i++]!="0";
 if(!v1){w.locked=t[i++]!="0";
 w.favorite=t[i++]!="0";
 
  auto tg=unesc(t[i++]);w.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
  w.note=unesc(t[i++]);}
 return true;}catch(...){return false;}}
std::string signature(const Wall&w){return w.id+"|"+std::to_string(w.cols)+"x"+std::to_string(w.rows)
 +"|"+std::to_string(w.pitch_x100)+"|"+std::to_string(w.brightness);}
} // namespace

Stats stats(const Wall&w){Stats s;s.panels=1LL*w.cols*w.rows;
 s.width_px=1LL*w.cols*w.panel_w;s.height_px=1LL*w.rows*w.panel_h;
 s.pixels=s.width_px*s.height_px;
 double panel_m=w.panel_w*(w.pitch_x100/100.0)/1000.0;
 double panel_hm=w.panel_h*(w.pitch_x100/100.0)/1000.0;
 s.width_m=panel_m*w.cols;s.height_m=panel_hm*w.rows;
 s.aspect=s.height_px?double(s.width_px)/double(s.height_px):0;
 s.bandwidth_gbps=double(s.pixels)*w.refresh*w.bit_depth*3/1e9;
 s.est_kw=double(s.panels)*0.32*w.brightness/100.0;
 long long per_panel=1LL*w.panel_w*w.panel_h;
 s.ports_needed=w.port_cap_px>0?int((s.pixels+w.port_cap_px-1)/w.port_cap_px):0;
 s.panels_per_port=w.ports>0?int((s.panels+w.ports-1)/w.ports):0;
 s.over_cap=per_panel*std::max(1,s.panels_per_port)>w.port_cap_px||s.ports_needed>w.ports;
 return s;}
std::vector<int> panel_order(const Wall&w){std::vector<int>o;
 for(int r=0;
 r<w.rows;
 r++){bool rev=w.serpentine&&(r%2==1);
 
  for(int k=0;
  k<w.cols;
  k++){int c=rev?w.cols-1-k:k;
  o.push_back(r*w.cols+c);
  }}return o;
  }
std::vector<int> port_of_panel(const Wall&w){auto ord=panel_order(w);
 std::vector<int>o(ord.size(),0);int per=std::max(1,stats(w).panels_per_port);
 for(size_t i=0;
 i<ord.size();
 i++)o[ord[i]]=std::min(w.ports-1,int(i)/per);
 return o;
 }
std::vector<long long> port_loads(const Wall&w){std::vector<long long>o(std::max(0,w.ports),0);
 for(int p:port_of_panel(w))if(p>=0&&p<w.ports)o[p]+=1LL*w.panel_w*w.panel_h;
 return o;
 }
bool validate(const Wall&w,std::string*e){
 if(w.id.empty()||w.name.empty())return fail(e,"id/nome vuoti");
 
 if(w.cols<1||w.cols>256||w.rows<1||w.rows>256)return fail(e,"griglia fuori range 1..256");
 
 if(w.panel_w<16||w.panel_w>4096||w.panel_h<16||w.panel_h>4096)return fail(e,"pannello px fuori range");
 
 if(w.pitch_x100<50||w.pitch_x100>5000)return fail(e,"pitch fuori range 0.50..50mm");
 
 if(w.processor.empty())return fail(e,"processore vuoto");
 
 if(w.ports<1||w.ports>64)return fail(e,"porte fuori range 1..64");
 
 if(w.port_cap_px<10000||w.port_cap_px>100000000)return fail(e,"cap porta fuori range");
 
 if(w.brightness<0||w.brightness>100)return fail(e,"brightness fuori range 0..100");
 
 if(w.refresh<24||w.refresh>480)return fail(e,"refresh fuori range 24..480");
 
 if(w.bit_depth!=8&&w.bit_depth!=10&&w.bit_depth!=12&&w.bit_depth!=16)
  return fail(e,"bit depth deve essere 8/10/12/16");
 if(w.tags.size()>16)return fail(e,"troppi tag (max 16)");
 
 return true;}

Registry::Registry(){
 Wall a;a.id="main-wall";a.name="Main Wall";a.tags={"concert","main"};a.favorite=true;
 a.note="seed etichettato demo";
 Wall b;b.id="side-wall";b.name="Side Wall";b.cols=4;b.rows=6;b.pitch_x100=390;
 b.panel_w=128;b.panel_h=128;b.ports=2;b.tags={"concert","side"};b.brightness=70;
 walls_={a,b};
 Wall t=a;t.id="tpl-concert";t.name="Concert 16:9";templates_.push_back(t);
 t.id="tpl-theatre";t.name="Theatre backdrop";t.cols=12;t.rows=5;t.pitch_x100=480;
 t.panel_w=104;t.panel_h=104;t.brightness=60;templates_.push_back(t);
 t.id="tpl-outdoor";t.name="Outdoor daylight";t.cols=10;t.rows=6;t.pitch_x100=625;
 t.panel_w=80;t.panel_h=80;t.brightness=100;t.ports=6;templates_.push_back(t);
 log("seed demo (TX OFF)");}
const Wall* Registry::find(std::string_view id)const{
 for(auto&w:walls_)if(w.id==id)return &w;
 return nullptr;
 }
Wall* Registry::find_mut(std::string_view id){
 for(auto&w:walls_)if(w.id==id)return &w;
 return nullptr;
 }
bool Registry::upsert(Wall w,std::string*e){if(!validate(w,e))return false;
 if(auto*p=find_mut(w.id)){if(p->locked&&!(w==*p))return fail(e,"parete bloccata (locked)");
 
  *p=std::move(w);}else walls_.push_back(std::move(w));
 log("upsert");return true;}
bool Registry::remove(std::string_view id,std::string*e){auto*p=find_mut(id);
 if(!p)return fail(e,"parete non trovata");
 if(p->locked)return fail(e,"parete bloccata (locked)");
 
 walls_.erase(std::remove_if(walls_.begin(),walls_.end(),
  [&](const Wall&w){return w.id==id;}),walls_.end());log("remove");return true;}
bool Registry::duplicate(std::string_view id,std::string nid,std::string*e){
 auto*p=find(id);if(!p)return fail(e,"parete non trovata");
 if(find(nid))return fail(e,"id duplicato");
 Wall w=*p;
 w.id=nid;
 w.name+=" copy";
 w.locked=false;
 
 return upsert(std::move(w),e);}
bool Registry::rename(std::string_view id,std::string name,std::string*e){
 auto*p=find_mut(id);if(!p)return fail(e,"parete non trovata");
 if(p->locked)return fail(e,"parete bloccata (locked)");
 if(name.empty())return fail(e,"nome vuoto");
 
 p->name=std::move(name);log("rename");return true;}
bool Registry::move(std::string_view id,int delta,std::string*e){
 int i=-1;for(int k=0;k<(int)walls_.size();k++)if(walls_[k].id==id)i=k;
 if(i<0)return fail(e,"parete non trovata");
 
 int j=std::clamp(i+delta,0,(int)walls_.size()-1);
 Wall w=walls_[i];walls_.erase(walls_.begin()+i);walls_.insert(walls_.begin()+j,w);
 log("move");return true;}
bool Registry::set_locked(std::string_view id,bool v,std::string*e){
 auto*p=find_mut(id);if(!p)return fail(e,"parete non trovata");p->locked=v;log("lock");return true;}
bool Registry::set_favorite(std::string_view id,bool v,std::string*e){
 auto*p=find_mut(id);if(!p)return fail(e,"parete non trovata");p->favorite=v;log("favorite");return true;}
bool Registry::set_note(std::string_view id,std::string note,std::string*e){
 auto*p=find_mut(id);if(!p)return fail(e,"parete non trovata");
 if(p->locked)return fail(e,"parete bloccata (locked)");
 p->note=std::move(note);
 log("note");
 return true;
 }
BatchResult Registry::batch(const std::vector<std::string>&ids,std::string_view op,
                            std::string_view arg,int num){BatchResult r;
 std::set<std::string> seen;
 for(auto&id:ids){if(!seen.insert(id).second)continue;
 auto*p=find_mut(id);
 
  if(!p){r.missing++;
  continue;
  }
  bool unlock_op=(op=="unlock"||op=="lock"||op=="favorite"||op=="unfavorite");
  if(p->locked&&!unlock_op){r.skipped_locked++;
  continue;
  }
  bool ok=true;
  if(op=="delete")ok=remove(id);
  
  else if(op=="favorite")p->favorite=true;
  else if(op=="unfavorite")p->favorite=false;
  else if(op=="lock")p->locked=true;
  else if(op=="unlock")p->locked=false;
  else if(op=="add-tag"){if(std::find(p->tags.begin(),p->tags.end(),arg)==p->tags.end()
      &&p->tags.size()<16)p->tags.emplace_back(arg);else ok=false;}
  else if(op=="remove-tag"){auto it=std::find(p->tags.begin(),p->tags.end(),arg);
      if(it!=p->tags.end())p->tags.erase(it);
      else ok=false;
      }
  else if(op=="prefix-name")p->name=std::string(arg)+p->name;
  else if(op=="brightness"){int v=std::clamp(p->brightness+num,0,100);
      ok=v!=p->brightness;p->brightness=v;}
  else if(op=="cols"){int v=std::clamp(p->cols+num,1,256);ok=v!=p->cols;p->cols=v;}
  else if(op=="rows"){int v=std::clamp(p->rows+num,1,256);ok=v!=p->rows;p->rows=v;}
  else ok=false;
  if(ok)r.changed++;
  }
 log("batch "+std::string(op));return r;}
std::vector<Wall> Registry::search(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{std::vector<Wall>o;
 for(auto&w:walls_){if(fav&&!w.favorite)continue;
 if(locked&&!w.locked)continue;
 
  if(!tag.empty()&&std::find(w.tags.begin(),w.tags.end(),tag)==w.tags.end())continue;
  
  if(!text.empty()&&!has(w.id,text)&&!has(w.name,text)&&!has(w.processor,text)
     &&!has(tags_str(w),text)&&!has(w.note,text))continue;
  o.push_back(w);}
 auto key=[&](const Wall&w)->double{auto s=stats(w);
  switch(sort_idx){case 1:return s.pixels;case 2:return s.panels;case 3:return w.pitch_x100;
   case 4:return w.brightness;case 5:return s.est_kw;default:return 0;}};
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){return desc?a.name>b.name:a.name<b.name;
 });
 
 else if(sort_idx>0)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?key(a)>key(b):key(a)<key(b);});
 else if(desc)std::reverse(o.begin(),o.end());
 return o;}
std::vector<std::string> Registry::diagnostics()const{std::vector<std::string>o;
 std::set<std::string> names;
 for(auto&w:walls_){auto s=stats(w);
 
  if(s.over_cap)o.push_back(w.id+": porte insufficienti (servono "+
    std::to_string(s.ports_needed)+", configurate "+std::to_string(w.ports)+")");
  if(w.tags.empty())o.push_back(w.id+": nessun tag");
  
  if(!names.insert(lower(w.name)).second)o.push_back(w.id+": nome duplicato");
  
  if(w.brightness>95)o.push_back(w.id+": brightness quasi massima (termica)");
  
  if(std::abs(s.aspect-16.0/9.0)>0.35&&std::abs(s.aspect-4.0/3.0)>0.35)
   o.push_back(w.id+": aspect non standard per contenuti 16:9/4:3");}
 if(walls_.empty())o.push_back("registro vuoto");
 
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,cols,rows,width_px,height_px,pitch_mm,ports,ports_needed,brightness,est_kw,locked,favorite,tags\n";
 
 else if(fmt==2)o<<"| id | name | grid | px | pitch | ports | kW |\n|---|---|---|---|---|---|---|\n";
 else o<<"LED WALL REPORT (plan/preview, TX OFF)\n";
 for(auto&w:walls_){auto s=stats(w);
 char buf[512];
 
  if(fmt==1){std::snprintf(buf,sizeof buf,"%s,%s,%d,%d,%lld,%lld,%.2f,%d,%d,%d,%.2f,%d,%d,%s\n",
   w.id.c_str(),w.name.c_str(),w.cols,w.rows,s.width_px,s.height_px,w.pitch_x100/100.0,
   w.ports,s.ports_needed,w.brightness,s.est_kw,w.locked?1:0,w.favorite?1:0,tags_str(w).c_str());}
  else if(fmt==2){std::snprintf(buf,sizeof buf,"| %s | %s | %dx%d | %lldx%lld | %.2f | %d/%d | %.2f |\n",
   w.id.c_str(),w.name.c_str(),w.cols,w.rows,s.width_px,s.height_px,w.pitch_x100/100.0,
   w.ports,s.ports_needed,s.est_kw);}
  else{std::snprintf(buf,sizeof buf,"%s %s %dx%d %lldx%lldpx %.2fx%.2fm pitch %.2f ports %d (need %d) %.2fkW%s%s\n",
   w.id.c_str(),w.name.c_str(),w.cols,w.rows,s.width_px,s.height_px,s.width_m,s.height_m,
   w.pitch_x100/100.0,w.ports,s.ports_needed,s.est_kw,w.locked?" locked":"",s.over_cap?" OVER-CAP":"");}
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-LEDWALL-2\n";
 o<<"safety txOff=1 noProcessorContact=1\n";
 for(auto&w:walls_)o<<wall_line(w)<<"\n";
 
 for(auto&t:templates_)o<<"template "<<wall_line(t).substr(5)<<"\n";
 
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-LEDWALL-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-LEDWALL-SNAPSHOT-1")i++;
 
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-LEDWALL-1")v1=true;
 
 else if(!(i<lines.size()&&lines[i]=="LUMEN-LEDWALL-2"))
  return fail(e,"header codec non riconosciuto");
 i++;Registry tmp;tmp.walls_.clear();tmp.templates_.clear();tmp.saved_.clear();
 for(;
 i<lines.size();
 i++){auto&t=lines[i];
 if(t.empty()||t=="end")continue;
 
  auto tok=split(t,' ');
  if(tok[0]=="safety")continue;
  
  if(tok[0]=="wall"||tok[0]=="template"){Wall w;
  
   if(!parse_wall(tok,w,v1)||!validate(w,e))return fail(e,"riga parete non valida");
   
   (tok[0]=="wall"?tmp.walls_:tmp.templates_).push_back(w);}
  else if(tok[0]=="saved"&&tok.size()>=3)tmp.saved_.emplace_back(unesc(tok[1]),unesc(tok[2]));
  else if(tok[0]=="teach-excluded"&&tok.size()>=2)tmp.teach_excluded_.push_back(unesc(tok[1]));
  else return fail(e,"riga codec sconosciuta");}
 // duplicate ids rejected, state untouched on any failure above
 std::set<std::string> ids;for(auto&w:tmp.walls_)if(!ids.insert(w.id).second)
  return fail(e,"id duplicati nel codec");
 walls_=tmp.walls_;templates_=tmp.templates_;saved_=tmp.saved_;
 teach_excluded_=tmp.teach_excluded_;staged_.clear();log("decode");return true;}
bool Registry::import_policy(std::string_view data,int policy,std::string*e,BatchResult*counts){
 Registry tmp;if(!tmp.decode(data,e))return false;BatchResult r;
 if(policy==0){for(auto&w:tmp.walls_)if(find(w.id))return fail(e,"conflitto id (policy reject)");
 }
 for(auto w:tmp.walls_){auto*p=find_mut(w.id);
 
  if(!p){walls_.push_back(w);
  r.changed++;
  continue;
  }
  if(policy==1){r.missing++;
  continue;
  }
  if(policy==2){if(p->locked){r.skipped_locked++;
  continue;
  }*p=w;
  r.changed++;
  continue;
  }
  if(policy==3){std::string base=w.id+"-imported";
  w.id=base;
  int k=2;
  
   while(find(w.id))w.id=base+std::to_string(k++);
   w.locked=false;
   
   walls_.push_back(w);r.changed++;continue;}
  r.missing++;}
 if(counts)*counts=r;
 log("import");
 return true;
 }
bool Registry::add_template_from(std::string_view wid,std::string tid,std::string name,std::string*e){
 auto*p=find(wid);if(!p)return fail(e,"parete non trovata");
 for(auto&t:templates_)if(t.id==tid)return fail(e,"template duplicato");
 
 Wall t=*p;t.id=tid;t.name=name;t.locked=false;templates_.push_back(t);log("template-add");return true;}
bool Registry::rename_template(std::string_view tid,std::string name,std::string*e){
 for(auto&t:templates_)if(t.id==tid){if(name.empty())return fail(e,"nome vuoto");
 
  t.name=std::move(name);return true;}return fail(e,"template non trovato");}
bool Registry::remove_template(std::string_view tid,std::string*e){
 auto n=templates_.size();templates_.erase(std::remove_if(templates_.begin(),templates_.end(),
  [&](const Wall&t){return t.id==tid;}),templates_.end());
 return templates_.size()!=n?true:fail(e,"template non trovato");}
bool Registry::instantiate_template(std::string_view tid,std::string id,std::string name,std::string*e){
 for(auto&t:templates_)if(t.id==tid){Wall w=t;
 w.id=id;
 w.name=name;
 w.locked=false;
 
  if(find(id))return fail(e,"id duplicato");
  return upsert(std::move(w),e);
  }
 return fail(e,"template non trovato");}
bool Registry::save_search(std::string name,std::string query,std::string*e){
 if(name.empty())return fail(e,"nome ricerca vuoto");
 
 for(auto&s:saved_)if(s.first==name){s.second=query;
 return true;
 }
 saved_.emplace_back(std::move(name),std::move(query));return true;}
std::optional<std::string> Registry::saved_search(std::string_view name)const{
 for(auto&s:saved_)if(s.first==name)return s.second;
 return std::nullopt;
 }
bool Registry::delete_saved_search(std::string_view name){auto n=saved_.size();
 saved_.erase(std::remove_if(saved_.begin(),saved_.end(),
  [&](auto&s){return s.first==name;}),saved_.end());return saved_.size()!=n;}
std::vector<std::string> Registry::saved_search_names()const{
 std::vector<std::string>o;for(auto&s:saved_)o.push_back(s.first);return o;}
std::string Registry::ai_read()const{std::ostringstream o;
 o<<"walls="<<walls_.size()<<" templates="<<templates_.size()<<" txOff=1";
 for(auto&w:walls_){auto s=stats(w);
 o<<"\n"<<w.id<<" "<<s.width_px<<"x"<<s.height_px
  <<" ports "<<w.ports<<"/"<<s.ports_needed<<(s.over_cap?" over-cap":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Preset{const char*name;int cols,rows,pw,pitch,bright,ports;};
 static const Preset presets[]={{"concert",10,5,192,260,85,6},{"theatre",12,5,104,480,60,4},
  {"broadcast",8,4,192,190,70,6},{"outdoor",10,6,80,625,100,6},
  {"corporate",6,3,192,260,65,3},{"xr",14,6,128,390,90,8},{"custom",8,4,192,260,80,4}};
 const Preset* pr=&presets[6];for(auto&p:presets)if(purpose==p.name)pr=&p;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;
 variant<8;
 variant++){Wall w;
 w.id="ai-"+std::string(pr->name)+
   (variant?"-"+std::to_string(variant):"");w.name="AI "+std::string(pr->name)+" wall";
  w.cols=pr->cols+variant;w.rows=pr->rows;w.panel_w=w.panel_h=pr->pw;
  w.pitch_x100=pr->pitch;w.brightness=std::clamp(pr->bright+(energy-50)/5,0,100);
  w.ports=pr->ports;w.tags={std::string(pr->name)};w.tags.insert(w.tags.end(),want.begin(),want.end());
  w.note="proposta AI deterministica, da verificare";
  if(find(w.id))continue;
  
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(w))!=teach_excluded_.end())continue;
  
  double score=50-std::abs(w.brightness-energy)*0.3-variant*2;
  for(auto&x:walls_){if(fav_only&&!x.favorite)continue;
  
   for(auto&t:w.tags)if(std::find(x.tags.begin(),x.tags.end(),t)!=x.tags.end())score+=4;
   
   if(x.favorite)score+=2;
   }
  if(stats(w).over_cap)score-=25;
  
  if(!have||score>best.score){best={w,score,std::string(pr->name),
   "preset scopo + tag preferiti + fit brightness/energia"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";
 return std::nullopt;
 }
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.wall);
 std::ostringstream o;o<<(validate(p.wall,&e)?"valid":"invalid: "+e)
  <<(find(p.wall.id)?" duplicate-id":"")<<(s.over_cap?" over-cap":"")
  <<" "<<s.width_px<<"x"<<s.height_px<<"px ports "<<p.wall.ports<<"/"<<s.ports_needed
  <<" score "<<p.score<<" txOff=1";return o.str();}
bool Registry::apply_proposal(const Proposal&p,std::string*e){
 if(find(p.wall.id))return fail(e,"id duplicato");
 
 if(!validate(p.wall,e))return false;
 walls_.push_back(p.wall);
 log("ai-apply");
 return true;
 }
bool Registry::teach(std::string_view verdict,const Proposal&p,std::string*e){
 if(verdict=="accept"){log("teach-accept");
 return true;
 }
 if(verdict=="reject"){teach_excluded_.push_back(signature(p.wall));
 log("teach-reject");
 return true;
 }
 if(verdict=="edit"){log("teach-edit");
 return true;
 }
 return fail(e,"verdict teach sconosciuto");}
std::string Registry::explain(const Proposal&p)const{std::ostringstream o;
 o<<"purpose="<<p.purpose<<" score="<<p.score<<" rationale="<<p.rationale
  <<" inputs=registry "<<walls_.size()<<" walls, teach-excluded "<<teach_excluded_.size()
  <<" envelope=brightness 0..100, porte<=64, output bloccato (TX OFF)";return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*p=find(id);if(!p)return fail(e,"parete non trovata");
 if(!validate(*p,e))return false;
 staged_=std::string(id);
 log("stage-intent");
 return true;
 }
bool Registry::request_output(bool on,std::string*e)const{
 if(on)return fail(e,"output bloccato: demo mode, TX OFF (interlock)");
 return true;
 }
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{std::ostringstream o;
 auto rows=search(text,sort_idx,desc,tag,fav,locked);
 o<<"{\"txOff\":true,\"count\":"<<walls_.size()<<",\"shown\":"<<rows.size()
  <<",\"staged\":\""<<jesc(staged_)<<"\",\"walls\":[";
 for(size_t i=0;
 i<rows.size();
 i++){auto&w=rows[i];
 auto s=stats(w);
 if(i)o<<',';
 
  o<<"{\"id\":\""<<jesc(w.id)<<"\",\"name\":\""<<jesc(w.name)<<"\",\"cols\":"<<w.cols
   <<",\"rows\":"<<w.rows<<",\"panelW\":"<<w.panel_w<<",\"panelH\":"<<w.panel_h
   <<",\"pitch\":"<<(w.pitch_x100/100.0)<<",\"processor\":\""<<jesc(w.processor)
   <<"\",\"ports\":"<<w.ports<<",\"portsNeeded\":"<<s.ports_needed
   <<",\"brightness\":"<<w.brightness<<",\"refresh\":"<<w.refresh
   <<",\"bitDepth\":"<<w.bit_depth<<",\"serpentine\":"<<(w.serpentine?"true":"false")
   <<",\"locked\":"<<(w.locked?"true":"false")<<",\"favorite\":"<<(w.favorite?"true":"false")
   <<",\"note\":\""<<jesc(w.note)<<"\",\"tags\":[";
  for(size_t k=0;
  k<w.tags.size();
  k++){if(k)o<<',';
  o<<'"'<<jesc(w.tags[k])<<'"';
  }
  o<<"],\"widthPx\":"<<s.width_px<<",\"heightPx\":"<<s.height_px
   <<",\"panels\":"<<s.panels<<",\"widthM\":"<<s.width_m<<",\"heightM\":"<<s.height_m
   <<",\"estKw\":"<<s.est_kw<<",\"bandwidthGbps\":"<<s.bandwidth_gbps
   <<",\"overCap\":"<<(s.over_cap?"true":"false")<<",\"portLoads\":[";
  auto loads=port_loads(w);for(size_t k=0;k<loads.size();k++){if(k)o<<',';o<<loads[k];}
  o<<"]}";}
 o<<"],\"templates\":[";
 for(size_t i=0;
 i<templates_.size();
 i++){if(i)o<<',';
 
  o<<"{\"id\":\""<<jesc(templates_[i].id)<<"\",\"name\":\""<<jesc(templates_[i].name)<<"\"}";}
 o<<"],\"savedSearches\":[";
 for(size_t i=0;
 i<saved_.size();
 i++){if(i)o<<',';
 o<<'"'<<jesc(saved_[i].first)<<'"';
 }
 o<<"],\"diagnostics\":[";
 auto d=diagnostics();for(size_t i=0;i<d.size();i++){if(i)o<<',';o<<'"'<<jesc(d[i])<<'"';}
 o<<"],\"audit\":[";
 size_t start=audit_.size()>8?audit_.size()-8:0;
 for(size_t i=start;
 i<audit_.size();
 i++){if(i>start)o<<',';
 o<<'"'<<jesc(audit_[i])<<'"';
 }
 o<<"]}";return o.str();}
} // namespace lumen::ledwalldepth

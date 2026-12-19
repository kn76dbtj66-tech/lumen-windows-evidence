#include "lumen/presetdepth/presetdepth.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
namespace lumen::presetdepth {
namespace {
std::string lower(std::string s){for(char&c:s)c=char(std::tolower((unsigned char)c));return s;}
bool has(std::string_view h,std::string_view n){
 if(n.empty())return true;if(n.size()>h.size())return false;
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
 if(p==std::string_view::npos)break;a=p+1;}return o;}
std::string jesc(std::string_view s){std::string o;for(char c:s){if(c=='"'||c=='\\'){o+='\\';o+=c;}
 else if(c=='\n')o+="\\n";else o+=c;}return o;}
std::string tags_str(const Preset&p){std::string o;for(size_t i=0;i<p.tags.size();i++){if(i)o+=",";o+=p.tags[i];}return o;}
bool fail(std::string*e,const char*m){if(e)*e=m;return false;}
const char* kPools[]={"All","Dimmer","Position","Color","Focus","Beam"};
std::string preset_line(const Preset&p){std::ostringstream o;
 o<<"preset "<<esc(p.id)<<' '<<esc(p.name)<<' '<<esc(p.pool)<<' '<<p.slot<<' '<<p.page
  <<' '<<p.fixtures<<' '<<p.values<<' '<<esc(p.attrs)<<' '<<p.fade_ms<<' '<<p.delay_ms
  <<' '<<(p.locked?1:0)<<' '<<(p.favorite?1:0)<<' '<<esc(tags_str(p))<<' '<<esc(p.note);
 return o.str();}
bool parse_preset(const std::vector<std::string>&t,Preset&p,bool v1){
 if(t.size()<(v1?11u:15u))return false;
 try{size_t i=1;p.id=unesc(t[i++]);p.name=unesc(t[i++]);p.pool=unesc(t[i++]);
 p.slot=std::stoi(t[i++]);p.page=std::stoi(t[i++]);p.fixtures=std::stoi(t[i++]);
 p.values=std::stoi(t[i++]);p.attrs=unesc(t[i++]);p.fade_ms=std::stoi(t[i++]);
 p.delay_ms=std::stoi(t[i++]);
 if(!v1){p.locked=t[i++]!="0";p.favorite=t[i++]!="0";
  auto tg=unesc(t[i++]);p.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
  p.note=unesc(t[i++]);}
 return true;}catch(...){return false;}}
std::string signature(const Preset&p){return p.id+"|"+p.pool+"|"+std::to_string(p.slot)
 +"|"+std::to_string(p.fade_ms)+"|"+std::to_string(p.values);}
} // namespace
Stats stats(const Preset&p){Stats s;
 s.attr_count=p.attrs.empty()?0:int(split(p.attrs,',').size());
 s.total_ms=p.fade_ms+p.delay_ms;s.empty=p.values<=0;
 double denom=double(std::max(1,p.fixtures))*std::max(1,s.attr_count);
 s.coverage=p.values/denom;
 s.density=p.fixtures>0?double(p.values)/p.fixtures:0;return s;}
bool validate(const Preset&p,std::string*e){
 if(p.id.empty()||p.name.empty())return fail(e,"id/nome vuoti");
 bool pool_ok=false;for(auto* k:kPools)if(p.pool==k)pool_ok=true;
 if(!pool_ok)return fail(e,"pool sconosciuto (All/Dimmer/Position/Color/Focus/Beam)");
 if(p.slot<1||p.slot>999)return fail(e,"slot fuori range 1..999");
 if(p.page<1||p.page>99)return fail(e,"pagina fuori range 1..99");
 if(p.fixtures<0||p.fixtures>100000)return fail(e,"fixture fuori range");
 if(p.values<0||p.values>1000000)return fail(e,"valori fuori range");
 if(p.fade_ms<0||p.fade_ms>600000)return fail(e,"fade fuori range 0..600000ms");
 if(p.delay_ms<0||p.delay_ms>600000)return fail(e,"delay fuori range 0..600000ms");
 if(p.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Preset a;a.id="preset-open";a.name="Open White";a.pool="All";a.slot=1;a.fixtures=24;
 a.values=96;a.attrs="DIMMER,PAN,TILT,WHITE";a.fade_ms=2000;a.favorite=true;
 a.tags={"concert","open"};a.note="seed etichettato demo";
 Preset b;b.id="preset-blue";b.name="Deep Blue";b.pool="Color";b.slot=2;b.fixtures=24;
 b.values=72;b.attrs="RED,GREEN,BLUE";b.fade_ms=3000;b.tags={"concert","color"};
 presets_={a,b};
 Preset t=a;t.id="tpl-concert";t.name="Concert open";templates_.push_back(t);
 t.id="tpl-theatre";t.name="Theatre warm";t.pool="Dimmer";t.fade_ms=5000;
 t.attrs="DIMMER,AMBER";t.values=48;templates_.push_back(t);
 t.id="tpl-club";t.name="Club snap";t.pool="Beam";t.fade_ms=0;
 t.attrs="GOBO,PRISM,IRIS";t.values=72;templates_.push_back(t);
 log("seed demo (TX OFF)");}
const Preset* Registry::find(std::string_view id)const{
 for(auto&p:presets_)if(p.id==id)return &p;return nullptr;}
Preset* Registry::find_mut(std::string_view id){
 for(auto&p:presets_)if(p.id==id)return &p;return nullptr;}
bool Registry::upsert(Preset p,std::string*e){if(!validate(p,e))return false;
 if(auto*q=find_mut(p.id)){if(q->locked&&!(p==*q))return fail(e,"preset bloccato (locked)");
  *q=std::move(p);}else presets_.push_back(std::move(p));
 log("upsert");return true;}
bool Registry::remove(std::string_view id,std::string*e){auto*q=find_mut(id);
 if(!q)return fail(e,"preset non trovato");
 if(q->locked)return fail(e,"preset bloccato (locked)");
 presets_.erase(std::remove_if(presets_.begin(),presets_.end(),
  [&](const Preset&p){return p.id==id;}),presets_.end());log("remove");return true;}
bool Registry::duplicate(std::string_view id,std::string nid,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"preset non trovato");
 if(find(nid))return fail(e,"id duplicato");
 Preset p=*q;p.id=nid;p.name+=" copy";p.locked=false;
 // duplicate takes next free slot in same pool/page (no slot collision)
 std::set<int> used;for(auto&x:presets_)if(x.pool==p.pool&&x.page==p.page)used.insert(x.slot);
 while(used.count(p.slot)&&p.slot<999)p.slot++;
 return upsert(std::move(p),e);}
bool Registry::rename(std::string_view id,std::string name,std::string*e){
 auto*q=find_mut(id);if(!q)return fail(e,"preset non trovato");
 if(q->locked)return fail(e,"preset bloccato (locked)");
 if(name.empty())return fail(e,"nome vuoto");
 q->name=std::move(name);log("rename");return true;}
bool Registry::move(std::string_view id,int delta,std::string*e){
 int i=-1;for(int k=0;k<(int)presets_.size();k++)if(presets_[k].id==id)i=k;
 if(i<0)return fail(e,"preset non trovato");
 int j=std::clamp(i+delta,0,(int)presets_.size()-1);
 Preset p=presets_[i];presets_.erase(presets_.begin()+i);
 presets_.insert(presets_.begin()+j,p);log("move");return true;}
bool Registry::set_locked(std::string_view id,bool v,std::string*e){
 auto*q=find_mut(id);if(!q)return fail(e,"preset non trovato");q->locked=v;log("lock");return true;}
bool Registry::set_favorite(std::string_view id,bool v,std::string*e){
 auto*q=find_mut(id);if(!q)return fail(e,"preset non trovato");q->favorite=v;log("favorite");return true;}
bool Registry::set_note(std::string_view id,std::string note,std::string*e){
 auto*q=find_mut(id);if(!q)return fail(e,"preset non trovato");
 if(q->locked)return fail(e,"preset bloccato (locked)");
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
  else if(op=="fade"){int v=std::clamp(q->fade_ms+num,0,600000);
      ok=v!=q->fade_ms;q->fade_ms=v;}
  else if(op=="delay"){int v=std::clamp(q->delay_ms+num,0,600000);
      ok=v!=q->delay_ms;q->delay_ms=v;}
  else if(op=="slot"){int v=std::clamp(q->slot+num,1,999);
      ok=v!=q->slot;q->slot=v;}
  else ok=false;
  if(ok)r.changed++;}
 log("batch "+std::string(op));return r;}
std::vector<Preset> Registry::search(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{std::vector<Preset>o;
 for(auto&p:presets_){if(fav&&!p.favorite)continue;
  if(locked&&!p.locked)continue;
  if(!tag.empty()&&std::find(p.tags.begin(),p.tags.end(),tag)==p.tags.end())continue;
  if(!text.empty()&&!has(p.id,text)&&!has(p.name,text)&&!has(p.pool,text)
     &&!has(p.attrs,text)&&!has(tags_str(p),text)&&!has(p.note,text))continue;
  o.push_back(p);}
 auto key=[&](const Preset&p)->double{auto s=stats(p);
  switch(sort_idx){case 1:return p.values;case 2:return p.fixtures;
   case 3:return p.fade_ms;case 4:return p.slot;case 5:return s.coverage;
   default:return 0;}};
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?key(a)>key(b):key(a)<key(b);});
 else if(desc)std::reverse(o.begin(),o.end());
 return o;}
std::vector<std::string> Registry::diagnostics()const{std::vector<std::string>o;
 std::set<std::string> names,slots;
 for(auto&p:presets_){auto s=stats(p);
  if(s.empty)o.push_back(p.id+": preset vuoto (0 valori)");
  if(p.fixtures==0)o.push_back(p.id+": nessuna fixture");
  if(p.attrs.empty())o.push_back(p.id+": nessun attributo");
  std::string key=p.pool+"/"+std::to_string(p.page)+"/"+std::to_string(p.slot);
  if(!slots.insert(key).second)o.push_back(p.id+": slot duplicato in pool "+key);
  if(p.tags.empty())o.push_back(p.id+": nessun tag");
  if(!names.insert(lower(p.name)).second)o.push_back(p.id+": nome duplicato");
  if(p.fade_ms>10000)o.push_back(p.id+": fade molto lungo (>10s)");
  if(s.coverage>1.0)o.push_back(p.id+": valori oltre fixture x attributi");}
 if(presets_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,pool,slot,page,fixtures,values,attrs,fade_ms,delay_ms,coverage,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | pool | slot | fixtures | values | fade ms |\n|---|---|---|---|---|---|---|\n";
 else o<<"PRESET POOL REPORT (registry, recall intent only, TX OFF)\n";
 for(auto&p:presets_){auto s=stats(p);char buf[640];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%d,%d,%d,%d,%s,%d,%d,%.3f,%d,%d,%s\n",
   p.id.c_str(),p.name.c_str(),p.pool.c_str(),p.slot,p.page,p.fixtures,p.values,
   p.attrs.c_str(),p.fade_ms,p.delay_ms,s.coverage,p.locked?1:0,p.favorite?1:0,tags_str(p).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %d | %d | %d | %d |\n",
   p.id.c_str(),p.name.c_str(),p.pool.c_str(),p.slot,p.fixtures,p.values,p.fade_ms);
  else std::snprintf(buf,sizeof buf,"%s %s pool=%s slot=%d page=%d fixtures=%d values=%d attrs=%s fade=%dms delay=%dms coverage=%.2f%s%s\n",
   p.id.c_str(),p.name.c_str(),p.pool.c_str(),p.slot,p.page,p.fixtures,p.values,
   p.attrs.c_str(),p.fade_ms,p.delay_ms,s.coverage,p.locked?" locked":"",s.empty?" EMPTY":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-PRESET-2\n";
 o<<"safety txOff=1 recallIntentOnly=1\n";
 for(auto&p:presets_)o<<preset_line(p)<<"\n";
 for(auto&t:templates_)o<<"template "<<preset_line(t).substr(7)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-PRESET-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-PRESET-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-PRESET-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-PRESET-2"))
  return fail(e,"header codec non riconosciuto");
 i++;Registry tmp;tmp.presets_.clear();tmp.templates_.clear();tmp.saved_.clear();
 for(;i<lines.size();i++){auto&t=lines[i];
  if(t.empty()||t=="end")continue;
  auto tok=split(t,' ');
  if(tok[0]=="safety")continue;
  if(tok[0]=="preset"||tok[0]=="template"){Preset p;
   if(!parse_preset(tok,p,v1)||!validate(p,e))return fail(e,"riga preset non valida");
   (tok[0]=="preset"?tmp.presets_:tmp.templates_).push_back(p);}
  else if(tok[0]=="saved"&&tok.size()>=3)tmp.saved_.emplace_back(unesc(tok[1]),unesc(tok[2]));
  else if(tok[0]=="teach-excluded"&&tok.size()>=2)tmp.teach_excluded_.push_back(unesc(tok[1]));
  else return fail(e,"riga codec sconosciuta");}
 std::set<std::string> ids;for(auto&p:tmp.presets_)if(!ids.insert(p.id).second)
  return fail(e,"id duplicati nel codec");
 presets_=tmp.presets_;templates_=tmp.templates_;saved_=tmp.saved_;
 teach_excluded_=tmp.teach_excluded_;staged_.clear();log("decode");return true;}
bool Registry::import_policy(std::string_view data,int policy,std::string*e,BatchResult*counts){
 Registry tmp;if(!tmp.decode(data,e))return false;BatchResult r;
 if(policy==0){for(auto&p:tmp.presets_)if(find(p.id))return fail(e,"conflitto id (policy reject)");}
 for(auto p:tmp.presets_){auto*q=find_mut(p.id);
  if(!q){presets_.push_back(p);r.changed++;continue;}
  if(policy==1){r.missing++;continue;}
  if(policy==2){if(q->locked){r.skipped_locked++;continue;}*q=p;r.changed++;continue;}
  if(policy==3){std::string base=p.id+"-imported";p.id=base;int k=2;
   while(find(p.id))p.id=base+std::to_string(k++);
   p.locked=false;presets_.push_back(p);r.changed++;continue;}
  r.missing++;}
 if(counts)*counts=r;log("import");return true;}
bool Registry::add_template_from(std::string_view pid,std::string tid,std::string name,std::string*e){
 auto*q=find(pid);if(!q)return fail(e,"preset non trovato");
 for(auto&t:templates_)if(t.id==tid)return fail(e,"template duplicato");
 Preset t=*q;t.id=tid;t.name=name;t.locked=false;templates_.push_back(t);
 log("template-add");return true;}
bool Registry::rename_template(std::string_view tid,std::string name,std::string*e){
 for(auto&t:templates_)if(t.id==tid){if(name.empty())return fail(e,"nome vuoto");
  t.name=std::move(name);return true;}return fail(e,"template non trovato");}
bool Registry::remove_template(std::string_view tid,std::string*e){
 auto n=templates_.size();templates_.erase(std::remove_if(templates_.begin(),templates_.end(),
  [&](const Preset&t){return t.id==tid;}),templates_.end());
 return templates_.size()!=n?true:fail(e,"template non trovato");}
bool Registry::instantiate_template(std::string_view tid,std::string id,std::string name,std::string*e){
 for(auto&t:templates_)if(t.id==tid){Preset p=t;p.id=id;p.name=name;p.locked=false;
  if(find(id))return fail(e,"id duplicato");
  std::set<int> used;for(auto&x:presets_)if(x.pool==p.pool&&x.page==p.page)used.insert(x.slot);
  while(used.count(p.slot)&&p.slot<999)p.slot++;
  return upsert(std::move(p),e);}
 return fail(e,"template non trovato");}
bool Registry::save_search(std::string name,std::string query,std::string*e){
 if(name.empty())return fail(e,"nome ricerca vuoto");
 for(auto&s:saved_)if(s.first==name){s.second=query;return true;}
 saved_.emplace_back(std::move(name),std::move(query));return true;}
std::optional<std::string> Registry::saved_search(std::string_view name)const{
 for(auto&s:saved_)if(s.first==name)return s.second;return std::nullopt;}
bool Registry::delete_saved_search(std::string_view name){auto n=saved_.size();
 saved_.erase(std::remove_if(saved_.begin(),saved_.end(),
  [&](auto&s){return s.first==name;}),saved_.end());return saved_.size()!=n;}
std::vector<std::string> Registry::saved_search_names()const{
 std::vector<std::string>o;for(auto&s:saved_)o.push_back(s.first);return o;}
std::string Registry::ai_read()const{std::ostringstream o;
 o<<"presets="<<presets_.size()<<" templates="<<templates_.size()<<" txOff=1";
 for(auto&p:presets_){auto s=stats(p);
  o<<"\n"<<p.id<<" pool "<<p.pool<<" slot "<<p.slot<<" values "<<p.values
   <<" coverage "<<s.coverage<<(s.empty?" empty":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*pool,*attrs;int fixtures,values,fade;};
 static const Base bases[]={{"concert","All","DIMMER,PAN,TILT,WHITE",24,96,2000},
  {"theatre","Dimmer","DIMMER,AMBER",32,64,5000},
  {"club","Beam","GOBO,PRISM,IRIS,STROBE",16,64,0},
  {"broadcast","Color","RED,GREEN,BLUE,WHITE",12,48,1500},
  {"corporate","Position","PAN,TILT,ZOOM",8,24,2500},
  {"worship","All","DIMMER,AMBER,WHITE",20,60,4000},
  {"custom","All","DIMMER,PAN,TILT",16,48,2000}};
 const Base* bs=&bases[6];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Preset p;
  p.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  p.name="AI "+std::string(bs->name)+" preset";p.pool=bs->pool;p.attrs=bs->attrs;
  p.fixtures=bs->fixtures+variant*2;p.values=bs->values+variant*4;
  p.fade_ms=std::clamp(bs->fade+(50-energy)*20,0,600000);
  std::set<int> used;for(auto&x:presets_)if(x.pool==p.pool&&x.page==p.page)used.insert(x.slot);
  p.slot=1;while(used.count(p.slot)&&p.slot<999)p.slot++;
  p.tags={std::string(bs->name)};p.tags.insert(p.tags.end(),want.begin(),want.end());
  p.note="proposta AI deterministica, da verificare";
  if(find(p.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(p))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&x:presets_){if(fav_only&&!x.favorite)continue;
   for(auto&t:p.tags)if(std::find(x.tags.begin(),x.tags.end(),t)!=x.tags.end())score+=4;
   if(x.favorite)score+=2;}
  if(stats(p).empty)score-=25;
  if(!have||score>best.score){best={p,score,std::string(bs->name),
   "preset scopo + tag preferiti + fit fade/energia"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.preset);
 std::ostringstream o;o<<(validate(p.preset,&e)?"valid":"invalid: "+e)
  <<(find(p.preset.id)?" duplicate-id":"")<<(s.empty?" empty":"")
  <<" pool "<<p.preset.pool<<" slot "<<p.preset.slot<<" values "<<p.preset.values
  <<" coverage "<<s.coverage<<" score "<<p.score<<" txOff=1";return o.str();}
bool Registry::apply_proposal(const Proposal&p,std::string*e){
 if(find(p.preset.id))return fail(e,"id duplicato");
 if(!validate(p.preset,e))return false;
 presets_.push_back(p.preset);log("ai-apply");return true;}
bool Registry::teach(std::string_view verdict,const Proposal&p,std::string*e){
 if(verdict=="accept"){log("teach-accept");return true;}
 if(verdict=="reject"){teach_excluded_.push_back(signature(p.preset));
  log("teach-reject");return true;}
 if(verdict=="edit"){log("teach-edit");return true;}
 return fail(e,"verdict teach sconosciuto");}
std::string Registry::explain(const Proposal&p)const{std::ostringstream o;
 o<<"purpose="<<p.purpose<<" score="<<p.score<<" rationale="<<p.rationale
  <<" inputs=registry "<<presets_.size()<<" presets, teach-excluded "<<teach_excluded_.size()
  <<" envelope=fade 0..600000ms, slot 1..999, recall intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"preset non trovato");
 if(!validate(*q,e))return false;
 if(stats(*q).empty)return fail(e,"preset vuoto: recall intent rifiutato");
 staged_=std::string(id);log("stage-recall-intent");return true;}
bool Registry::request_output(bool on,std::string*e)const{
 if(on)return fail(e,"output bloccato: demo mode, TX OFF (interlock)");
 return true;}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{std::ostringstream o;
 auto rows=search(text,sort_idx,desc,tag,fav,locked);
 o<<"{\"txOff\":true,\"count\":"<<presets_.size()<<",\"shown\":"<<rows.size()
  <<",\"staged\":\""<<jesc(staged_)<<"\",\"presets\":[";
 for(size_t i=0;i<rows.size();i++){auto&p=rows[i];auto s=stats(p);if(i)o<<',';
  o<<"{\"id\":\""<<jesc(p.id)<<"\",\"name\":\""<<jesc(p.name)<<"\",\"pool\":\""
   <<jesc(p.pool)<<"\",\"slot\":"<<p.slot<<",\"page\":"<<p.page
   <<",\"fixtures\":"<<p.fixtures<<",\"values\":"<<p.values
   <<",\"attrs\":\""<<jesc(p.attrs)<<"\",\"fadeMs\":"<<p.fade_ms
   <<",\"delayMs\":"<<p.delay_ms<<",\"locked\":"<<(p.locked?"true":"false")
   <<",\"favorite\":"<<(p.favorite?"true":"false")<<",\"note\":\""<<jesc(p.note)
   <<"\",\"tags\":[";
  for(size_t k=0;k<p.tags.size();k++){if(k)o<<',';o<<'"'<<jesc(p.tags[k])<<'"';}
  o<<"],\"coverage\":"<<s.coverage<<",\"density\":"<<s.density
   <<",\"attrCount\":"<<s.attr_count<<",\"totalMs\":"<<s.total_ms
   <<",\"empty\":"<<(s.empty?"true":"false")<<"}";}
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
} // namespace lumen::presetdepth

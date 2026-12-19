#include "lumen/selsync/seldepth.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <tuple>
#include <unordered_set>
namespace lumen::seldepth {
namespace {
bool fail(std::string* e,const std::string& m){if(e)*e=m;return false;}
std::string lower(std::string s){for(auto&c:s)c=char(std::tolower((unsigned char)c));return s;}
std::string trim(const std::string&s){auto b=s.find_first_not_of(" \t\r\n");if(b==std::string::npos)return"";return s.substr(b,s.find_last_not_of(" \t\r\n")-b+1);}
bool slug_ok(const std::string&s){if(s.empty()||s.size()>64)return false;for(char c:s)if(!(std::islower((unsigned char)c)||std::isdigit((unsigned char)c)||c=='-'||c=='_'))return false;return std::isalnum((unsigned char)s.front());}
std::vector<std::string> norm_tags(const std::vector<std::string>&in,bool*ok){std::vector<std::string>o;std::set<std::string>seen;*ok=true;for(auto t:in){t=lower(trim(t));if(t.empty()||t.size()>32||t.find_first_of(",\t\n|")!=std::string::npos){*ok=false;return{};}if(seen.insert(t).second)o.push_back(t);}if(o.size()>16)*ok=false;return o;}
std::string esc(const std::string&s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='\t')o+="\\t";else if(c=='\n')o+="\\n";else o+=c;}return o;}
std::string unesc(const std::string&s){std::string o;for(std::size_t i=0;i<s.size();++i){if(s[i]=='\\'&&i+1<s.size()){++i;o+=s[i]=='t'?'\t':s[i]=='n'?'\n':s[i];}else o+=s[i];}return o;}
std::vector<std::string> split(const std::string&s,char d){std::vector<std::string>o;std::size_t b=0;for(;;){auto p=s.find(d,b);o.push_back(s.substr(b,p==std::string::npos?p:p-b));if(p==std::string::npos)return o;b=p+1;}}
std::string join(const std::vector<std::string>&v,const char*d){std::string o;for(std::size_t i=0;i<v.size();++i){if(i)o+=d;o+=v[i];}return o;}
bool parse_int(const std::string&s,int&v){try{std::size_t n=0;v=std::stoi(s,&n);return n==s.size();}catch(...){return false;}}
bool params_ok(int mode,int filter,int seed,int step,int blocks,int wings,int groups,int centre,int offset,int repeat,int scope,int source,std::string*e){
 if(mode<0||mode>9)return fail(e,"mode fuori range 0..9");
 if(filter<0||filter>2)return fail(e,"filter fuori range 0..2");
 if(seed<0||seed>999999)return fail(e,"seed fuori range 0..999999");
 if(step<1||step>32)return fail(e,"step fuori range 1..32");
 if(blocks<1||blocks>64)return fail(e,"blocks fuori range 1..64");
 if(wings<1||wings>8)return fail(e,"wings fuori range 1..8");
 if(groups<0||groups>64)return fail(e,"groups fuori range 0..64");
 if(centre<0||centre>3)return fail(e,"centre fuori range 0..3");
 if(offset<0||offset>63)return fail(e,"offset fuori range 0..63");
 if(repeat<1||repeat>64)return fail(e,"repeat fuori range 1..64");
 if(scope<0||scope>2)return fail(e,"scope fuori range 0..2");
 if(source<0||source>4)return fail(e,"source fuori range 0..4");
 return true;}
} // namespace
bool Registry::validate(const SelTransform&a,std::string*e){
 if(!slug_ok(a.id))return fail(e,"id selection transform non valido (slug minuscolo): "+a.id);
 if(trim(a.name).empty()||a.name.size()>96)return fail(e,"nome selection transform vuoto/troppo lungo");
 if(!params_ok(a.mode,a.filter,a.seed,a.step,a.blocks,a.wings,a.groups,a.centre,a.offset,a.repeat,a.scope,a.source,e))return false;
 bool ok=false;norm_tags(a.tags,&ok);if(!ok)return fail(e,"tag selection transform non validi");
 if(a.note.size()>512)return fail(e,"nota troppo lunga");return true;}
bool Registry::put(SelTransform a,std::string*e){bool ok=false;a.tags=norm_tags(a.tags,&ok);a.name=trim(a.name);
 if(!ok)return fail(e,"tag selection transform non validi");
 if(!validate(a,e))return false;auto it=items_.find(a.id);
 if(it!=items_.end()&&it->second.locked)return fail(e,"selection transform bloccato: "+a.id+" (sblocca esplicitamente)");
 if(it==items_.end())order_.push_back(a.id);items_[a.id]=std::move(a);return true;}
std::optional<SelTransform> Registry::find(std::string_view id)const{auto it=items_.find(id);return it==items_.end()?std::nullopt:std::optional<SelTransform>(it->second);}
bool Registry::erase(std::string_view id,std::string*e){auto it=items_.find(id);
 if(it==items_.end())return fail(e,"selection transform non trovato: "+std::string(id));
 if(it->second.locked)return fail(e,"selection transform bloccato: "+std::string(id));
 items_.erase(it);order_.erase(std::remove(order_.begin(),order_.end(),std::string(id)),order_.end());return true;}
bool Registry::put_template(TransformTemplate t,std::string*e){bool ok=false;t.tags=norm_tags(t.tags,&ok);t.name=trim(t.name);
 if(!slug_ok(t.id))return fail(e,"id template non valido: "+t.id);
 if(t.name.empty()||t.name.size()>96)return fail(e,"nome template vuoto/troppo lungo");
 if(!ok)return fail(e,"tag template non validi");
 if(!params_ok(t.mode,t.filter,t.seed,t.step,t.blocks,t.wings,t.groups,t.centre,t.offset,t.repeat,t.scope,t.source,e))return false;
 templates_[t.id]=std::move(t);return true;}
std::optional<TransformTemplate> Registry::find_template(std::string_view id)const{auto it=templates_.find(id);return it==templates_.end()?std::nullopt:std::optional<TransformTemplate>(it->second);}
bool Registry::erase_template(std::string_view id,std::string*e){if(!templates_.erase(std::string(id)))return fail(e,"template non trovato: "+std::string(id));return true;}
bool Registry::apply_template(std::string_view aid,std::string_view tid,std::string*e){
 auto a=find(aid);if(!a)return fail(e,"selection transform non trovato: "+std::string(aid));
 auto t=find_template(tid);if(!t)return fail(e,"template non trovato: "+std::string(tid));
 if(a->locked)return fail(e,"selection transform bloccato: "+std::string(aid));
 a->mode=t->mode;a->filter=t->filter;a->seed=t->seed;a->step=t->step;a->blocks=t->blocks;a->wings=t->wings;a->groups=t->groups;
 a->centre=t->centre;a->offset=t->offset;a->repeat=t->repeat;
 a->scope=t->scope;a->source=t->source;a->invert=t->invert;a->mirror=t->mirror;a->tags=t->tags;
 items_[a->id]=*a;return true;}
bool Registry::add_template_from(std::string tid,std::string name,std::string_view aid,std::string*e){
 auto a=find(aid);if(!a)return fail(e,"selection transform non trovato: "+std::string(aid));
 if(templates_.count(tid))return fail(e,"template gia' esistente: "+tid);
 return put_template({tid,name,a->mode,a->filter,a->seed,a->step,a->blocks,a->wings,a->groups,a->centre,a->offset,a->repeat,a->scope,a->source,a->invert,a->mirror,a->tags},e);}
bool Registry::rename_template(std::string_view tid,std::string name,std::string*e){
 auto t=find_template(tid);if(!t)return fail(e,"template non trovato: "+std::string(tid));t->name=name;return put_template(*t,e);}
bool Registry::instantiate_template(std::string_view tid,std::string aid,std::string name,int mode,int seed,int filter,SelTransform*created,std::string*e){
 auto t=find_template(tid);if(!t)return fail(e,"template non trovato: "+std::string(tid));
 if(items_.count(aid))return fail(e,"selection transform gia' esistente: "+aid);
 SelTransform a;a.id=aid;a.name=name;a.mode=mode;a.seed=seed;a.filter=filter;
 a.step=t->step;a.blocks=t->blocks;a.wings=t->wings;a.groups=t->groups;
 a.centre=t->centre;a.offset=t->offset;a.repeat=t->repeat;
 a.scope=t->scope;a.source=t->source;a.invert=t->invert;a.mirror=t->mirror;a.tags=t->tags;
 if(!put(a,e))return false;if(created)*created=a;return true;}
std::vector<SelTransform> Registry::entries()const{std::vector<SelTransform>o;o.reserve(order_.size());for(auto&id:order_){auto a=find(id);if(a)o.push_back(*a);}return o;}
std::vector<TransformTemplate> Registry::templates()const{std::vector<TransformTemplate>o;for(auto&[k,v]:templates_)o.push_back(v);return o;}
std::vector<SelTransform> Registry::search(const Filter&f,Sort sort,bool asc)const{
 std::vector<SelTransform>o;std::string text=lower(trim(f.text)),tag=lower(trim(f.tag));
 for(auto&a:entries()){if(f.mode>=0&&a.mode!=f.mode)continue;
  if(f.favorites_only&&!a.favorite)continue;if(f.locked_only&&!a.locked)continue;
  if(!tag.empty()&&std::find(a.tags.begin(),a.tags.end(),tag)==a.tags.end())continue;
  if(!text.empty()){std::string hay=lower(a.id+" "+a.name+" "+join(a.tags," ")+" "+a.note);
   if(hay.find(text)==std::string::npos)continue;}o.push_back(a);}
 if(sort!=Sort::registry)std::stable_sort(o.begin(),o.end(),[&](const SelTransform&a,const SelTransform&b){bool lt=false;
   switch(sort){case Sort::name:lt=lower(a.name)<lower(b.name);break;
    case Sort::mode:lt=(a.mode!=b.mode)?a.mode<b.mode:(a.seed!=b.seed)?a.seed<b.seed:a.filter<b.filter;break;
    case Sort::step:lt=a.step<b.step;break;
    case Sort::favorite:lt=(a.favorite!=b.favorite)?a.favorite:a.id<b.id;break;
    default:lt=a.id<b.id;}return asc?lt:!lt&&!(a.id==b.id);});
 else if(!asc)std::reverse(o.begin(),o.end());return o;}
bool Registry::set_locked(std::string_view id,bool v,std::string*e){auto it=items_.find(id);
 if(it==items_.end())return fail(e,"selection transform non trovato: "+std::string(id));it->second.locked=v;return true;}
bool Registry::set_favorite(std::string_view id,bool v,std::string*e){auto it=items_.find(id);
 if(it==items_.end())return fail(e,"selection transform non trovato: "+std::string(id));
 if(it->second.locked)return fail(e,"selection transform bloccato: "+std::string(id));it->second.favorite=v;return true;}
bool Registry::set_note(std::string_view id,std::string note,std::string*e){auto it=items_.find(id);
 if(it==items_.end())return fail(e,"selection transform non trovato: "+std::string(id));
 if(it->second.locked)return fail(e,"selection transform bloccato: "+std::string(id));
 if(note.size()>512)return fail(e,"nota troppo lunga");it->second.note=std::move(note);return true;}
bool Registry::move(std::string_view id,std::size_t idx,std::string*e){auto a=find(id);
 if(!a)return fail(e,"selection transform non trovato: "+std::string(id));
 if(a->locked)return fail(e,"selection transform bloccato: "+std::string(id));
 auto it=std::find(order_.begin(),order_.end(),std::string(id));order_.erase(it);
 idx=std::min(idx,order_.size());order_.insert(order_.begin()+(long)idx,std::string(id));return true;}
bool Registry::rename_id(std::string_view id,std::string nid,std::string*e){auto a=find(id);
 if(!a)return fail(e,"selection transform non trovato: "+std::string(id));
 if(a->locked)return fail(e,"selection transform bloccato: "+std::string(id));
 if(!slug_ok(nid))return fail(e,"nuovo id non valido: "+nid);
 if(items_.count(nid))return fail(e,"selection transform gia' esistente: "+nid);
 items_.erase(std::string(id));a->id=nid;items_[nid]=*a;
 std::replace(order_.begin(),order_.end(),std::string(id),nid);return true;}
std::optional<SelTransform> Registry::duplicate(std::string_view id,std::string nid,std::string*e){
 auto a=find(id);if(!a){fail(e,"selection transform non trovato: "+std::string(id));return std::nullopt;}
 if(items_.count(nid)){fail(e,"selection transform gia' esistente: "+nid);return std::nullopt;}
 if(a->mode==3||a->seed!=0){std::set<int> used;for(auto&q:entries())if(q.mode==a->mode)used.insert(q.seed);
  int seed=a->seed;do{++seed;}while(seed<=999999&&used.count(seed));
  if(seed>999999){fail(e,"nessun seed libero per duplicare");return std::nullopt;}a->seed=seed;}
 a->id=nid;a->locked=false;a->name+=" copia";
 if(!put(*a,e))return std::nullopt;return a;}
BatchResult Registry::batch(const std::vector<std::string>&ids,std::string_view op,std::string_view value_text,int value_int,std::string*e){
 BatchResult r;static const std::set<std::string>ops{"delete","add-tag","remove-tag","prefix-name","favorite","lock","set-mode","set-step","shift-seed","set-scope","set-wings"};
 if(!ops.count(std::string(op))){fail(e,"operazione batch sconosciuta: "+std::string(op));return r;}
 if(op=="set-mode"&&(value_int<0||value_int>9)){fail(e,"mode fuori range 0..9");return r;}
 if(op=="set-step"&&(value_int<1||value_int>32)){fail(e,"step fuori range 1..32");return r;}
 if(op=="set-scope"&&(value_int<0||value_int>2)){fail(e,"scope fuori range 0..2");return r;}
 if(op=="set-wings"&&(value_int<1||value_int>8)){fail(e,"wings fuori range 1..8");return r;}
 if(op=="shift-seed"&&(value_int<-999999||value_int>999999||value_int==0)){fail(e,"shift-seed fuori range !=0");return r;}
 std::string tag=lower(trim(std::string(value_text)));bool tag_ok=true;
 if(op=="add-tag"||op=="remove-tag")norm_tags({tag},&tag_ok);
 if(!tag_ok||((op=="add-tag"||op=="remove-tag")&&tag.empty())){fail(e,"tag batch non valido");return r;}
 r.valid=true;
 for(auto&id:ids){auto it=items_.find(id);if(it==items_.end()){++r.missing;continue;}SelTransform&a=it->second;
  if(op=="lock"){bool v=value_int!=0;if(a.locked==v)++r.skipped;else{a.locked=v;++r.changed;}continue;}
  if(a.locked){++r.locked;continue;}
  if(op=="delete"){erase(id);++r.changed;}
  else if(op=="add-tag"){if(std::find(a.tags.begin(),a.tags.end(),tag)!=a.tags.end()||a.tags.size()>=16)++r.skipped;else{a.tags.push_back(tag);++r.changed;}}
  else if(op=="remove-tag"){auto t=std::find(a.tags.begin(),a.tags.end(),tag);if(t==a.tags.end())++r.skipped;else{a.tags.erase(t);++r.changed;}}
  else if(op=="prefix-name"){std::string n=std::string(value_text)+a.name;if(trim(std::string(value_text)).empty()||n.size()>96)++r.skipped;else{a.name=n;++r.changed;}}
  else if(op=="favorite"){bool v=value_int!=0;if(a.favorite==v)++r.skipped;else{a.favorite=v;++r.changed;}}
  else if(op=="set-mode"){if(a.mode==value_int)++r.skipped;else{a.mode=value_int;++r.changed;}}
  else if(op=="set-step"){if(a.step==value_int)++r.skipped;else{a.step=value_int;++r.changed;}}
  else if(op=="set-scope"){if(a.scope==value_int)++r.skipped;else{a.scope=value_int;++r.changed;}}
  else if(op=="set-wings"){if(a.wings==value_int)++r.skipped;else{a.wings=value_int;++r.changed;}}
  else if(op=="shift-seed"){int np=a.seed+value_int;if(np<0||np>999999)++r.skipped;else{a.seed=np;++r.changed;}}}
 return r;}
Stats Registry::stats()const{Stats s;s.entries=items_.size();s.templates=templates_.size();
 std::map<std::string,int>names;std::map<std::string,std::string>cells;std::set<int>modes;
 for(auto&a:entries()){s.locked+=a.locked;s.favorites+=a.favorite;++names[lower(a.name)];modes.insert(a.mode);
  if(a.tags.empty())s.diagnostics.push_back("untagged: "+a.id);
  if(a.mode==3&&a.seed==0)s.diagnostics.push_back("shuffle-without-seed: "+a.id);
  if(a.mode!=3&&a.seed!=0)s.diagnostics.push_back("seed-unused: "+a.id+" seed="+std::to_string(a.seed));
  if(a.mode==0&&(a.filter!=0||a.step!=1||a.invert||a.mirror))s.diagnostics.push_back("original-with-params: "+a.id);
  if(a.mode==2&&!a.mirror&&a.wings>1)s.diagnostics.push_back("wing-without-mirror: "+a.id);
  if(a.mode==4&&a.invert)s.diagnostics.push_back("reverse-plus-invert-redundant: "+a.id);
  if(a.groups>0&&a.groups>a.blocks*8)s.diagnostics.push_back("groups-exceed-blocks: "+a.id);
  if(a.offset>=a.repeat&&a.repeat>1)s.diagnostics.push_back("offset-beyond-repeat: "+a.id);
  if(a.scope==2)s.diagnostics.push_back("preview-only: "+a.id);
  std::string cell=signature(a);auto it=cells.find(cell);
  if(it!=cells.end())s.diagnostics.push_back("signature-collision: "+cell+" "+it->second+"/"+a.id);
  else cells[cell]=a.id;}
 for(auto&[n,c]:names)if(c>1)s.diagnostics.push_back("duplicate-name: "+n);
 s.modes=modes.size();s.issue_count=s.diagnostics.size();return s;}
std::size_t Registry::favorite_tag_hits(const std::vector<std::string>&tags)const{std::size_t n=0;
 for(auto&a:entries())if(a.favorite)for(auto&t:tags)if(std::find(a.tags.begin(),a.tags.end(),lower(trim(t)))!=a.tags.end())++n;return n;}
std::optional<std::string> Registry::report(int format,std::string*e)const{
 if(format<0||format>2){fail(e,"formato report non valido 0..2");return std::nullopt;}
 auto st=stats();std::string o;
 if(format==1)o="id,name,mode,filter,seed,step,blocks,wings,groups,centre,offset,repeat,scope,source,invert,mirror,tags,locked,favorite\n";
 else if(format==2)o="# Selection order transforms report (S08.01, TX OFF)\n\n| id | name | mode | filter | seed | step | blocks | wings | groups | tags | locked | favorite |\n|---|---|---|---|---|---|---|---|---|---|---|---|\n";
 else o="Selection order transforms report S08.01 (output bloccato, TX OFF)\nentries="+std::to_string(st.entries)
   +" templates="+std::to_string(st.templates)+" modes="+std::to_string(st.modes)+" locked="+std::to_string(st.locked)
   +" favorites="+std::to_string(st.favorites)+" issues="+std::to_string(st.issue_count)+"\n";
 for(auto&a:entries()){
  if(format==1)o+=a.id+","+a.name+","+std::to_string(a.mode)+","+std::to_string(a.filter)+","+std::to_string(a.seed)+","+std::to_string(a.step)+","+std::to_string(a.blocks)+","+std::to_string(a.wings)+","+std::to_string(a.groups)+","+std::to_string(a.centre)+","+std::to_string(a.offset)+","+std::to_string(a.repeat)+","+std::to_string(a.scope)+","+std::to_string(a.source)+","+(a.invert?"1":"0")+","+(a.mirror?"1":"0")+","+join(a.tags,";")+","+(a.locked?"1":"0")+","+(a.favorite?"1":"0")+"\n";
  else if(format==2)o+="| "+a.id+" | "+a.name+" | "+std::to_string(a.mode)+" | "+std::to_string(a.filter)+" | "+std::to_string(a.seed)+" | "+std::to_string(a.step)+" | "+std::to_string(a.blocks)+" | "+std::to_string(a.wings)+" | "+std::to_string(a.groups)+" | "+join(a.tags,";")+" | "+(a.locked?"yes":"no")+" | "+(a.favorite?"yes":"no")+" |\n";
  else o+="- "+a.id+" "+a.name+" mode="+std::to_string(a.mode)+" filter="+std::to_string(a.filter)+" seed="+std::to_string(a.seed)+" step="+std::to_string(a.step)+" blocks="+std::to_string(a.blocks)+" wings="+std::to_string(a.wings)+" groups="+std::to_string(a.groups)+" tags="+join(a.tags,",")+(a.locked?" locked":"")+(a.favorite?" favorite":"")+"\n";}
 for(auto&d:st.diagnostics)o+=(format==1?"# ":"")+d+"\n";return o;}
std::string Registry::encode_entry(const SelTransform&a){
 return "sel\t"+a.id+"\t"+esc(a.name)+"\t"+std::to_string(a.mode)+"\t"+std::to_string(a.filter)
  +"\t"+std::to_string(a.seed)+"\t"+std::to_string(a.step)+"\t"+std::to_string(a.blocks)
  +"\t"+std::to_string(a.wings)+"\t"+std::to_string(a.groups)+"\t"+std::to_string(a.centre)
  +"\t"+std::to_string(a.offset)+"\t"+std::to_string(a.repeat)+"\t"+std::to_string(a.scope)
  +"\t"+std::to_string(a.source)+"\t"+(a.invert?"1":"0")+"\t"+(a.mirror?"1":"0")
  +"\t"+join(a.tags,",")+"\t"+(a.locked?"1":"0")+"\t"+(a.favorite?"1":"0")+"\t"+esc(a.note);}
std::optional<SelTransform> Registry::decode_entry(std::string_view line,std::string*e){
 auto f=split(std::string(line),'\t');
 if((f.size()!=21&&f.size()!=18)||f[0]!="sel"){fail(e,"riga selection transform non valida");return std::nullopt;}
 SelTransform a;a.id=f[1];a.name=unesc(f[2]);
 if(!parse_int(f[3],a.mode)||!parse_int(f[4],a.filter)||!parse_int(f[5],a.seed)
   ||!parse_int(f[6],a.step)||!parse_int(f[7],a.blocks)||!parse_int(f[8],a.wings)
   ||!parse_int(f[9],a.groups)||!parse_int(f[10],a.centre)||!parse_int(f[11],a.offset)
   ||!parse_int(f[12],a.repeat)||!parse_int(f[13],a.scope)||!parse_int(f[14],a.source))
  {fail(e,"parametri selection transform non validi");return std::nullopt;}
 a.invert=f[15]=="1";a.mirror=f[16]=="1";
 if(!f[17].empty())a.tags=split(f[17],',');
 if(f.size()==21){a.locked=f[18]=="1";a.favorite=f[19]=="1";a.note=unesc(f[20]);}
 bool ok=false;a.tags=norm_tags(a.tags,&ok);
 if(!validate(a,e))return std::nullopt;return a;}
std::string Registry::export_data()const{std::string o;o.reserve(64+items_.size()*160);o="LUMEN-SELDEPTH-2\n";
 for(auto&a:entries())o+=encode_entry(a)+"\n";
 for(auto&t:templates())o+="template\t"+t.id+"\t"+esc(t.name)+"\t"+std::to_string(t.mode)+"\t"+std::to_string(t.filter)+"\t"+std::to_string(t.seed)+"\t"+std::to_string(t.step)+"\t"+std::to_string(t.blocks)+"\t"+std::to_string(t.wings)+"\t"+std::to_string(t.groups)+"\t"+std::to_string(t.centre)+"\t"+std::to_string(t.offset)+"\t"+std::to_string(t.repeat)+"\t"+std::to_string(t.scope)+"\t"+std::to_string(t.source)+"\t"+(t.invert?"1":"0")+"\t"+(t.mirror?"1":"0")+"\t"+join(t.tags,",")+"\n";
 o+="order\t"+join(order_,",")+"\n";return o;}
bool Registry::import_data(std::string_view encoded,std::string*e){Registry tmp;ImportResult r;
 if(!tmp.import_policy(encoded,ImportPolicy::Reject,&r,e))return false;*this=std::move(tmp);return true;}
bool Registry::import_policy(std::string_view encoded,ImportPolicy policy,ImportResult*result,std::string*e){
 auto lines=split(std::string(encoded),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-SELDEPTH-2"&&lines[0]!="LUMEN-SELDEPTH-1"))
  return fail(e,"header codec seldepth non valido");
 Registry incoming;std::vector<std::string>in_order;
 for(std::size_t i=1;i<lines.size();++i){if(lines[i].empty())continue;auto f=split(lines[i],'\t');
  if(f[0]=="sel"){auto a=decode_entry(lines[i],e);if(!a)return false;
   if(incoming.items_.count(a->id))return fail(e,"selection transform duplicato in import: "+a->id);
   incoming.items_[a->id]=*a;incoming.order_.push_back(a->id);}
  else if(f[0]=="template"){if(f.size()!=18)return fail(e,"riga template non valida");
   TransformTemplate t;t.id=f[1];t.name=unesc(f[2]);
   if(!parse_int(f[3],t.mode)||!parse_int(f[4],t.filter)||!parse_int(f[5],t.seed)
     ||!parse_int(f[6],t.step)||!parse_int(f[7],t.blocks)||!parse_int(f[8],t.wings)
     ||!parse_int(f[9],t.groups)||!parse_int(f[10],t.centre)||!parse_int(f[11],t.offset)
     ||!parse_int(f[12],t.repeat)||!parse_int(f[13],t.scope)||!parse_int(f[14],t.source))
    return fail(e,"parametri template non validi");
   t.invert=f[15]=="1";t.mirror=f[16]=="1";if(!f[17].empty())t.tags=split(f[17],',');
   if(!incoming.put_template(t,e))return false;}
  else if(f[0]=="order"&&f.size()==2){if(!f[1].empty())in_order=split(f[1],',');}
  else return fail(e,"riga codec sconosciuta: "+f[0]);}
 if(!in_order.empty()){std::vector<std::string>ord;std::unordered_set<std::string>seen;
  for(auto&id:in_order)if(incoming.items_.count(id)&&seen.insert(id).second)ord.push_back(id);
  for(auto&id:incoming.order_)if(seen.insert(id).second)ord.push_back(id);incoming.order_=ord;}
 Registry merged=*this;ImportResult r;r.valid=true;
 for(auto&t:incoming.templates())if(!merged.templates_.count(t.id))merged.templates_[t.id]=t;
 for(auto&a:incoming.entries()){auto it=merged.items_.find(a.id);
  if(it==merged.items_.end()){merged.items_[a.id]=a;merged.order_.push_back(a.id);++r.added;}
  else if(policy==ImportPolicy::Reject)return fail(e,"selection transform gia' esistente: "+a.id);
  else if(policy==ImportPolicy::SkipExisting)++r.skipped;
  else if(policy==ImportPolicy::ReplaceUnlocked){if(it->second.locked)++r.skipped;else{it->second=a;++r.replaced;}}
  else{std::string nid=a.id+"-import";int n=2;while(merged.items_.count(nid))nid=a.id+"-import"+std::to_string(n++);
   SelTransform q=a;q.id=nid;q.locked=false;merged.items_[nid]=q;merged.order_.push_back(nid);++r.renamed;}}
 *this=std::move(merged);if(result)*result=r;return true;}
std::string signature(const SelTransform&a){return std::to_string(a.mode)+":"+std::to_string(a.filter)+":"+std::to_string(a.seed)+":"+std::to_string(a.step)+":"+std::to_string(a.blocks)+":"+std::to_string(a.wings)+":"+std::to_string(a.groups)+(a.invert?":i":"")+(a.mirror?":m":"");}
Proposal propose(const Registry&reg,const Request&req,const TeachFeedback&teach){
 Proposal out;std::string purpose=lower(trim(req.purpose));int energy=std::clamp(req.energy,0,100);
 struct Base{int mode,filter,seed,step,blocks,wings,groups,centre;bool invert,mirror;const char*why;};
 Base b{1,0,0,1,1,2,0,1,false,true,"custom: fan ali specchiate"};int purpose_score=20;
 auto has=[&](const char*k){return purpose.find(k)!=std::string::npos;};
 if(has("original")||has("originale")||has("reset")){b={0,0,0,1,1,1,0,1,false,false,"original: ordine catturato invariato"};purpose_score=40;}
 else if(has("shuffle")||has("casual")||has("random")){b={3,0,42,1,1,1,0,1,false,false,"shuffle: Fisher-Yates deterministico seed 42"};purpose_score=40;}
 else if(has("wing")||has("ala")||has("ali")||has("symmetric")||has("simmetr")){b={2,0,0,1,2,2,2,1,false,true,"wing: 2 ali specchiate, gruppi y"};purpose_score=40;}
 else if(has("reverse")||has("invert")||has("rovesc")){b={4,0,0,1,1,1,0,1,false,false,"reverse: ordine invertito"};purpose_score=40;}
 else if(has("chase")||has("odd")||has("dispari")||has("even")||has("pari")){b={5,1,0,2,1,1,0,1,false,false,"odd-even: dispari poi pari step 2"};purpose_score=40;}
 else if(has("centre")||has("center")||has("centro")){b={6,0,0,1,1,1,0,1,false,true,"centre-out: dal centro verso i bordi"};purpose_score=40;}
 else if(has("edges")||has("bordi")){b={7,0,0,1,1,1,0,1,false,true,"edges-in: dai bordi verso il centro"};purpose_score=40;}
 else if(has("grid")||has("griglia")){b={9,0,0,1,2,2,3,1,false,true,"grid: blocchi/ali/gruppi selgrid"};purpose_score=40;}
 else if(has("party")||has("club")||has("energia")){b={3,0,7,2,2,2,4,3,false,true,"party: shuffle seed 7 step 2 gruppi 4"};purpose_score=40;}
 else if(has("fan")||has("ventaglio")){b={1,0,0,1,1,2,0,1,false,true,"fan: distribuzione ali specchiate"};purpose_score=40;}
 SelTransform a;a.mode=b.mode;a.filter=b.filter;a.seed=b.seed;
 a.step=std::clamp(b.step+(energy>75?1:0),1,32);a.blocks=b.blocks;a.wings=b.wings;
 a.groups=std::clamp(b.groups+(energy>66?2:0),0,64);a.centre=b.centre;
 a.offset=0;a.repeat=1;a.scope=0;a.source=3;a.invert=b.invert;a.mirror=b.mirror;
 bool ok=false;a.tags=norm_tags(req.tags,&ok);if(!ok)a.tags.clear();if(a.tags.empty())a.tags={"ai"};
 a.favorite=req.favorite;
 std::string base_id="ai-"+(purpose.empty()?std::string("custom"):purpose.substr(0,24));
 for(auto&c:base_id)if(!std::islower((unsigned char)c)&&!std::isdigit((unsigned char)c))c='-';
 int variant=int(teach.rejected)+1;
 for(;;){a.id=base_id+"-"+std::to_string(variant);
  a.name="AI "+(purpose.empty()?std::string("custom"):purpose)+" "+std::to_string(variant);
  if(a.mode==3)a.seed=b.seed+variant-1;
  bool rejected=std::find(teach.rejected_signatures.begin(),teach.rejected_signatures.end(),signature(a))!=teach.rejected_signatures.end();
  if(!rejected&&!reg.find(a.id))break;if(++variant>50)break;}
 a.note="proposta AI deterministica locale";
 std::string err;out.valid=Registry::validate(a,&err);out.entry=a;
 int tag_score=int(std::min<std::size_t>(20,reg.favorite_tag_hits(a.tags)*5));
 int energy_fit=20-std::abs(energy-(a.mode==3?80:50))/5;
 out.score=std::clamp(purpose_score+tag_score+std::max(0,energy_fit),0,100);
 out.rationale=std::string(b.why)+"; energia "+std::to_string(energy);
 out.explain="purpose="+(purpose.empty()?std::string("custom"):purpose)+" score="+std::to_string(out.score)
  +" (purpose "+std::to_string(purpose_score)+" + favorite-tag "+std::to_string(tag_score)
  +" + energy-fit "+std::to_string(std::max(0,energy_fit))+") mode="+std::to_string(a.mode)
  +" seed="+std::to_string(a.seed)+" step="+std::to_string(a.step)
  +" envelope: seed/step limitati, nessun valore scritto, output bloccato TX OFF"
  +(out.valid?"":" INVALID: "+err);return out;}
std::string preview(const Registry&reg,const SelTransform&a){std::string err;
 if(!Registry::validate(a,&err))return "invalid: "+err;std::string o="valid";
 if(reg.find(a.id))o+="; duplicate-id: "+a.id;
 for(auto&q:reg.entries()){if(lower(q.name)==lower(a.name)&&q.id!=a.id)o+="; duplicate-name: "+q.id;
  if(signature(q)==signature(a)&&q.id!=a.id)o+="; signature-collision: "+q.id;}
 if(a.mode==3&&a.seed==0)o+="; shuffle-without-seed-warning";
 if(a.mode==0&&(a.filter!=0||a.step!=1||a.invert||a.mirror))o+="; original-with-params-warning";
 if(a.scope==2)o+="; preview-only-warning";
 o+="; envelope ok, nessun valore scritto, output bloccato TX OFF";return o;}
} // namespace lumen::seldepth

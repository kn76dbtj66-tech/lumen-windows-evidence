#include "lumen/cuedata/cuedepth.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <tuple>
#include <unordered_set>
namespace lumen::cuedepth {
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
bool params_ok(int list,int part,int cue,int fin,int fout,int delay,int follow,int attr,int adelay,int afade,int tracking,int trigger,std::string*e){
 if(list<1||list>64)return fail(e,"list_no fuori range 1..64");
 if(part<0||part>63)return fail(e,"part fuori range 0..63");
 if(cue<0||cue>999900)return fail(e,"cue_x100 fuori range 0..999900");
 if(fin<0||fin>600000||fout<0||fout>600000)return fail(e,"fade fuori range 0..600000 ms");
 if(delay<0||delay>600000)return fail(e,"delay fuori range 0..600000 ms");
 if(follow<-1||follow>3600000)return fail(e,"follow_ms fuori range -1..3600000");
 if(attr<0||attr>7)return fail(e,"attr_class fuori range 0..7");
 if(adelay<0||adelay>600000||afade<0||afade>600000)return fail(e,"attr timing fuori range 0..600000 ms");
 if(tracking<0||tracking>2)return fail(e,"tracking fuori range 0..2");
 if(trigger<0||trigger>4)return fail(e,"trigger fuori range 0..4");
 return true;}
} // namespace
bool Registry::validate(const CueTiming&a,std::string*e){
 if(!slug_ok(a.id))return fail(e,"id cue timing non valido (slug minuscolo): "+a.id);
 if(trim(a.name).empty()||a.name.size()>96)return fail(e,"nome cue timing vuoto/troppo lungo");
 if(!params_ok(a.list_no,a.part,a.cue_x100,a.fade_in_ms,a.fade_out_ms,a.delay_ms,a.follow_ms,a.attr_class,a.attr_delay_ms,a.attr_fade_ms,a.tracking,a.trigger,e))return false;
 bool ok=false;norm_tags(a.tags,&ok);if(!ok)return fail(e,"tag cue timing non validi");
 if(a.note.size()>512)return fail(e,"nota troppo lunga");return true;}
bool Registry::put(CueTiming a,std::string*e){bool ok=false;a.tags=norm_tags(a.tags,&ok);a.name=trim(a.name);
 if(!ok)return fail(e,"tag cue timing non validi");
 if(!validate(a,e))return false;auto it=items_.find(a.id);
 if(it!=items_.end()&&it->second.locked)return fail(e,"cue timing bloccato: "+a.id+" (sblocca esplicitamente)");
 if(it==items_.end())order_.push_back(a.id);items_[a.id]=std::move(a);return true;}
std::optional<CueTiming> Registry::find(std::string_view id)const{auto it=items_.find(id);return it==items_.end()?std::nullopt:std::optional<CueTiming>(it->second);}
bool Registry::erase(std::string_view id,std::string*e){auto it=items_.find(id);
 if(it==items_.end())return fail(e,"cue timing non trovato: "+std::string(id));
 if(it->second.locked)return fail(e,"cue timing bloccato: "+std::string(id));
 items_.erase(it);order_.erase(std::remove(order_.begin(),order_.end(),std::string(id)),order_.end());return true;}
bool Registry::put_template(TimingTemplate t,std::string*e){bool ok=false;t.tags=norm_tags(t.tags,&ok);t.name=trim(t.name);
 if(!slug_ok(t.id))return fail(e,"id template non valido: "+t.id);
 if(t.name.empty()||t.name.size()>96)return fail(e,"nome template vuoto/troppo lungo");
 if(!ok)return fail(e,"tag template non validi");
 if(!params_ok(1,0,100,t.fade_in_ms,t.fade_out_ms,t.delay_ms,t.follow_ms,t.attr_class,t.attr_delay_ms,t.attr_fade_ms,t.tracking,t.trigger,e))return false;
 templates_[t.id]=std::move(t);return true;}
std::optional<TimingTemplate> Registry::find_template(std::string_view id)const{auto it=templates_.find(id);return it==templates_.end()?std::nullopt:std::optional<TimingTemplate>(it->second);}
bool Registry::erase_template(std::string_view id,std::string*e){if(!templates_.erase(std::string(id)))return fail(e,"template non trovato: "+std::string(id));return true;}
bool Registry::apply_template(std::string_view aid,std::string_view tid,std::string*e){
 auto a=find(aid);if(!a)return fail(e,"cue timing non trovato: "+std::string(aid));
 auto t=find_template(tid);if(!t)return fail(e,"template non trovato: "+std::string(tid));
 if(a->locked)return fail(e,"cue timing bloccato: "+std::string(aid));
 a->fade_in_ms=t->fade_in_ms;a->fade_out_ms=t->fade_out_ms;a->delay_ms=t->delay_ms;a->follow_ms=t->follow_ms;
 a->attr_class=t->attr_class;a->attr_delay_ms=t->attr_delay_ms;a->attr_fade_ms=t->attr_fade_ms;
 a->tracking=t->tracking;a->trigger=t->trigger;a->block_cue=t->block_cue;a->mib=t->mib;a->tags=t->tags;
 items_[a->id]=*a;return true;}
bool Registry::add_template_from(std::string tid,std::string name,std::string_view aid,std::string*e){
 auto a=find(aid);if(!a)return fail(e,"cue timing non trovato: "+std::string(aid));
 if(templates_.count(tid))return fail(e,"template gia' esistente: "+tid);
 return put_template({tid,name,a->fade_in_ms,a->fade_out_ms,a->delay_ms,a->follow_ms,a->attr_class,a->attr_delay_ms,a->attr_fade_ms,a->tracking,a->trigger,a->block_cue,a->mib,a->tags},e);}
bool Registry::rename_template(std::string_view tid,std::string name,std::string*e){
 auto t=find_template(tid);if(!t)return fail(e,"template non trovato: "+std::string(tid));t->name=name;return put_template(*t,e);}
bool Registry::instantiate_template(std::string_view tid,std::string aid,std::string name,int list_no,int cue_x100,int part,CueTiming*created,std::string*e){
 auto t=find_template(tid);if(!t)return fail(e,"template non trovato: "+std::string(tid));
 if(items_.count(aid))return fail(e,"cue timing gia' esistente: "+aid);
 CueTiming a;a.id=aid;a.name=name;a.list_no=list_no;a.cue_x100=cue_x100;a.part=part;
 a.fade_in_ms=t->fade_in_ms;a.fade_out_ms=t->fade_out_ms;a.delay_ms=t->delay_ms;a.follow_ms=t->follow_ms;
 a.attr_class=t->attr_class;a.attr_delay_ms=t->attr_delay_ms;a.attr_fade_ms=t->attr_fade_ms;
 a.tracking=t->tracking;a.trigger=t->trigger;a.block_cue=t->block_cue;a.mib=t->mib;a.tags=t->tags;
 if(!put(a,e))return false;if(created)*created=a;return true;}
std::vector<CueTiming> Registry::entries()const{std::vector<CueTiming>o;o.reserve(order_.size());for(auto&id:order_){auto a=find(id);if(a)o.push_back(*a);}return o;}
std::vector<TimingTemplate> Registry::templates()const{std::vector<TimingTemplate>o;for(auto&[k,v]:templates_)o.push_back(v);return o;}
std::vector<CueTiming> Registry::search(const Filter&f,Sort sort,bool asc)const{
 std::vector<CueTiming>o;std::string text=lower(trim(f.text)),tag=lower(trim(f.tag));
 for(auto&a:entries()){if(f.list_no>=0&&a.list_no!=f.list_no)continue;
  if(f.favorites_only&&!a.favorite)continue;if(f.locked_only&&!a.locked)continue;
  if(!tag.empty()&&std::find(a.tags.begin(),a.tags.end(),tag)==a.tags.end())continue;
  if(!text.empty()){std::string hay=lower(a.id+" "+a.name+" "+join(a.tags," ")+" "+a.note);
   if(hay.find(text)==std::string::npos)continue;}o.push_back(a);}
 if(sort!=Sort::registry)std::stable_sort(o.begin(),o.end(),[&](const CueTiming&a,const CueTiming&b){bool lt=false;
   switch(sort){case Sort::name:lt=lower(a.name)<lower(b.name);break;
    case Sort::cue:lt=(a.list_no!=b.list_no)?a.list_no<b.list_no:(a.cue_x100!=b.cue_x100)?a.cue_x100<b.cue_x100:a.part<b.part;break;
    case Sort::fade:lt=a.fade_in_ms<b.fade_in_ms;break;
    case Sort::favorite:lt=(a.favorite!=b.favorite)?a.favorite:a.id<b.id;break;
    default:lt=a.id<b.id;}return asc?lt:!lt&&!(a.id==b.id);});
 else if(!asc)std::reverse(o.begin(),o.end());return o;}
bool Registry::set_locked(std::string_view id,bool v,std::string*e){auto it=items_.find(id);
 if(it==items_.end())return fail(e,"cue timing non trovato: "+std::string(id));it->second.locked=v;return true;}
bool Registry::set_favorite(std::string_view id,bool v,std::string*e){auto it=items_.find(id);
 if(it==items_.end())return fail(e,"cue timing non trovato: "+std::string(id));
 if(it->second.locked)return fail(e,"cue timing bloccato: "+std::string(id));it->second.favorite=v;return true;}
bool Registry::set_note(std::string_view id,std::string note,std::string*e){auto it=items_.find(id);
 if(it==items_.end())return fail(e,"cue timing non trovato: "+std::string(id));
 if(it->second.locked)return fail(e,"cue timing bloccato: "+std::string(id));
 if(note.size()>512)return fail(e,"nota troppo lunga");it->second.note=std::move(note);return true;}
bool Registry::move(std::string_view id,std::size_t idx,std::string*e){auto a=find(id);
 if(!a)return fail(e,"cue timing non trovato: "+std::string(id));
 if(a->locked)return fail(e,"cue timing bloccato: "+std::string(id));
 auto it=std::find(order_.begin(),order_.end(),std::string(id));order_.erase(it);
 idx=std::min(idx,order_.size());order_.insert(order_.begin()+(long)idx,std::string(id));return true;}
bool Registry::rename_id(std::string_view id,std::string nid,std::string*e){auto a=find(id);
 if(!a)return fail(e,"cue timing non trovato: "+std::string(id));
 if(a->locked)return fail(e,"cue timing bloccato: "+std::string(id));
 if(!slug_ok(nid))return fail(e,"nuovo id non valido: "+nid);
 if(items_.count(nid))return fail(e,"cue timing gia' esistente: "+nid);
 items_.erase(std::string(id));a->id=nid;items_[nid]=*a;
 std::replace(order_.begin(),order_.end(),std::string(id),nid);return true;}
std::optional<CueTiming> Registry::duplicate(std::string_view id,std::string nid,std::string*e){
 auto a=find(id);if(!a){fail(e,"cue timing non trovato: "+std::string(id));return std::nullopt;}
 if(items_.count(nid)){fail(e,"cue timing gia' esistente: "+nid);return std::nullopt;}
 std::set<std::tuple<int,int,int>> used;for(auto&q:entries())used.insert({q.list_no,q.cue_x100,q.part});
 int cue=a->cue_x100,part=a->part;
 do{++part;if(part>63){part=0;cue+=100;}}while(cue<=999900&&used.count({a->list_no,cue,part}));
 if(cue>999900){fail(e,"nessuna part/cue libera per duplicare");return std::nullopt;}
 a->id=nid;a->locked=false;a->name+=" copia";a->cue_x100=cue;a->part=part;
 if(!put(*a,e))return std::nullopt;return a;}
BatchResult Registry::batch(const std::vector<std::string>&ids,std::string_view op,std::string_view value_text,int value_int,std::string*e){
 BatchResult r;static const std::set<std::string>ops{"delete","add-tag","remove-tag","prefix-name","favorite","lock","set-fade-in","shift-list","set-tracking"};
 if(!ops.count(std::string(op))){fail(e,"operazione batch sconosciuta: "+std::string(op));return r;}
 if(op=="set-fade-in"&&(value_int<0||value_int>600000)){fail(e,"fade-in fuori range 0..600000");return r;}
 if(op=="set-tracking"&&(value_int<0||value_int>2)){fail(e,"tracking fuori range 0..2");return r;}
 if(op=="shift-list"&&(value_int<-63||value_int>63||value_int==0)){fail(e,"shift-list fuori range -63..63 !=0");return r;}
 std::string tag=lower(trim(std::string(value_text)));bool tag_ok=true;
 if(op=="add-tag"||op=="remove-tag")norm_tags({tag},&tag_ok);
 if(!tag_ok||((op=="add-tag"||op=="remove-tag")&&tag.empty())){fail(e,"tag batch non valido");return r;}
 r.valid=true;
 for(auto&id:ids){auto it=items_.find(id);if(it==items_.end()){++r.missing;continue;}CueTiming&a=it->second;
  if(op=="lock"){bool v=value_int!=0;if(a.locked==v)++r.skipped;else{a.locked=v;++r.changed;}continue;}
  if(a.locked){++r.locked;continue;}
  if(op=="delete"){erase(id);++r.changed;}
  else if(op=="add-tag"){if(std::find(a.tags.begin(),a.tags.end(),tag)!=a.tags.end()||a.tags.size()>=16)++r.skipped;else{a.tags.push_back(tag);++r.changed;}}
  else if(op=="remove-tag"){auto t=std::find(a.tags.begin(),a.tags.end(),tag);if(t==a.tags.end())++r.skipped;else{a.tags.erase(t);++r.changed;}}
  else if(op=="prefix-name"){std::string n=std::string(value_text)+a.name;if(trim(std::string(value_text)).empty()||n.size()>96)++r.skipped;else{a.name=n;++r.changed;}}
  else if(op=="favorite"){bool v=value_int!=0;if(a.favorite==v)++r.skipped;else{a.favorite=v;++r.changed;}}
  else if(op=="set-fade-in"){if(a.fade_in_ms==value_int)++r.skipped;else{a.fade_in_ms=value_int;++r.changed;}}
  else if(op=="set-tracking"){if(a.tracking==value_int)++r.skipped;else{a.tracking=value_int;++r.changed;}}
  else if(op=="shift-list"){int np=a.list_no+value_int;if(np<1||np>64)++r.skipped;else{a.list_no=np;++r.changed;}}}
 return r;}
Stats Registry::stats()const{Stats s;s.entries=items_.size();s.templates=templates_.size();
 std::map<std::string,int>names;std::map<std::tuple<int,int,int>,std::string>cells;std::set<int>lists;
 std::set<std::tuple<int,int>>bases;
 for(auto&a:entries()){if(a.part==0)bases.insert({a.list_no,a.cue_x100});}
 for(auto&a:entries()){s.locked+=a.locked;s.favorites+=a.favorite;++names[lower(a.name)];lists.insert(a.list_no);
  if(a.tags.empty())s.diagnostics.push_back("untagged: "+a.id);
  if(a.part>0&&!bases.count({a.list_no,a.cue_x100}))s.diagnostics.push_back("part-without-base: "+a.id);
  if(a.fade_in_ms==0&&a.trigger==0&&!a.mib)s.diagnostics.push_back("zero-fade-snap: "+a.id);
  if(a.fade_in_ms>120000)s.diagnostics.push_back("long-fade: "+a.id+" fade="+std::to_string(a.fade_in_ms)+"ms");
  if(a.trigger==1&&a.follow_ms<0)s.diagnostics.push_back("follow-without-time: "+a.id);
  if(a.attr_class!=0&&a.attr_delay_ms>a.delay_ms+a.fade_in_ms)s.diagnostics.push_back("attr-delay-exceeds-fade: "+a.id);
  if(a.mib&&a.fade_in_ms>0)s.diagnostics.push_back("mib-with-fade: "+a.id);
  auto cell=std::make_tuple(a.list_no,a.cue_x100,a.part);auto it=cells.find(cell);
  if(it!=cells.end())s.diagnostics.push_back("cue-part-collision: L"+std::to_string(a.list_no)+" Q"+std::to_string(a.cue_x100)+"p"+std::to_string(a.part)+" "+it->second+"/"+a.id);
  else cells[cell]=a.id;}
 for(auto&[n,c]:names)if(c>1)s.diagnostics.push_back("duplicate-name: "+n);
 s.lists=lists.size();s.issue_count=s.diagnostics.size();return s;}
std::size_t Registry::favorite_tag_hits(const std::vector<std::string>&tags)const{std::size_t n=0;
 for(auto&a:entries())if(a.favorite)for(auto&t:tags)if(std::find(a.tags.begin(),a.tags.end(),lower(trim(t)))!=a.tags.end())++n;return n;}
std::optional<std::string> Registry::report(int format,std::string*e)const{
 if(format<0||format>2){fail(e,"formato report non valido 0..2");return std::nullopt;}
 auto st=stats();std::string o;
 if(format==1)o="id,name,list,cue_x100,part,fade_in_ms,fade_out_ms,delay_ms,follow_ms,attr_class,attr_delay_ms,attr_fade_ms,tracking,trigger,block,mib,tags,locked,favorite\n";
 else if(format==2)o="# Part cue & per-attribute timing report (S12.01, TX OFF)\n\n| id | name | list | cue | part | fade-in | attr | tracking | tags | locked | favorite |\n|---|---|---|---|---|---|---|---|---|---|---|\n";
 else o="Part cue timing report S12.01 (output bloccato, TX OFF)\nentries="+std::to_string(st.entries)
   +" templates="+std::to_string(st.templates)+" lists="+std::to_string(st.lists)+" locked="+std::to_string(st.locked)
   +" favorites="+std::to_string(st.favorites)+" issues="+std::to_string(st.issue_count)+"\n";
 for(auto&a:entries()){
  if(format==1)o+=a.id+","+a.name+","+std::to_string(a.list_no)+","+std::to_string(a.cue_x100)+","+std::to_string(a.part)+","+std::to_string(a.fade_in_ms)+","+std::to_string(a.fade_out_ms)+","+std::to_string(a.delay_ms)+","+std::to_string(a.follow_ms)+","+std::to_string(a.attr_class)+","+std::to_string(a.attr_delay_ms)+","+std::to_string(a.attr_fade_ms)+","+std::to_string(a.tracking)+","+std::to_string(a.trigger)+","+(a.block_cue?"1":"0")+","+(a.mib?"1":"0")+","+join(a.tags,";")+","+(a.locked?"1":"0")+","+(a.favorite?"1":"0")+"\n";
  else if(format==2)o+="| "+a.id+" | "+a.name+" | "+std::to_string(a.list_no)+" | "+std::to_string(a.cue_x100/100.0)+" | "+std::to_string(a.part)+" | "+std::to_string(a.fade_in_ms)+" | "+std::to_string(a.attr_class)+" | "+std::to_string(a.tracking)+" | "+join(a.tags,";")+" | "+(a.locked?"yes":"no")+" | "+(a.favorite?"yes":"no")+" |\n";
  else o+="- "+a.id+" "+a.name+" L"+std::to_string(a.list_no)+" Q"+std::to_string(a.cue_x100)+"p"+std::to_string(a.part)+" fade="+std::to_string(a.fade_in_ms)+"/"+std::to_string(a.fade_out_ms)+" delay="+std::to_string(a.delay_ms)+" follow="+std::to_string(a.follow_ms)+" attr="+std::to_string(a.attr_class)+" tags="+join(a.tags,",")+(a.locked?" locked":"")+(a.favorite?" favorite":"")+"\n";}
 for(auto&d:st.diagnostics)o+=(format==1?"# ":"")+d+"\n";return o;}
std::string Registry::encode_entry(const CueTiming&a){
 return "cue\t"+a.id+"\t"+esc(a.name)+"\t"+std::to_string(a.list_no)+"\t"+std::to_string(a.part)
  +"\t"+std::to_string(a.cue_x100)+"\t"+std::to_string(a.fade_in_ms)+"\t"+std::to_string(a.fade_out_ms)
  +"\t"+std::to_string(a.delay_ms)+"\t"+std::to_string(a.follow_ms)+"\t"+std::to_string(a.attr_class)
  +"\t"+std::to_string(a.attr_delay_ms)+"\t"+std::to_string(a.attr_fade_ms)+"\t"+std::to_string(a.tracking)
  +"\t"+std::to_string(a.trigger)+"\t"+(a.block_cue?"1":"0")+"\t"+(a.mib?"1":"0")
  +"\t"+join(a.tags,",")+"\t"+(a.locked?"1":"0")+"\t"+(a.favorite?"1":"0")+"\t"+esc(a.note);}
std::optional<CueTiming> Registry::decode_entry(std::string_view line,std::string*e){
 auto f=split(std::string(line),'\t');
 if((f.size()!=21&&f.size()!=18)||f[0]!="cue"){fail(e,"riga cue timing non valida");return std::nullopt;}
 CueTiming a;a.id=f[1];a.name=unesc(f[2]);
 if(!parse_int(f[3],a.list_no)||!parse_int(f[4],a.part)||!parse_int(f[5],a.cue_x100)
   ||!parse_int(f[6],a.fade_in_ms)||!parse_int(f[7],a.fade_out_ms)||!parse_int(f[8],a.delay_ms)
   ||!parse_int(f[9],a.follow_ms)||!parse_int(f[10],a.attr_class)||!parse_int(f[11],a.attr_delay_ms)
   ||!parse_int(f[12],a.attr_fade_ms)||!parse_int(f[13],a.tracking)||!parse_int(f[14],a.trigger))
  {fail(e,"parametri cue timing non validi");return std::nullopt;}
 a.block_cue=f[15]=="1";a.mib=f[16]=="1";
 if(!f[17].empty())a.tags=split(f[17],',');
 if(f.size()==21){a.locked=f[18]=="1";a.favorite=f[19]=="1";a.note=unesc(f[20]);}
 bool ok=false;a.tags=norm_tags(a.tags,&ok);
 if(!validate(a,e))return std::nullopt;return a;}
std::string Registry::export_data()const{std::string o;o.reserve(64+items_.size()*160);o="LUMEN-CUEDEPTH-2\n";
 for(auto&a:entries())o+=encode_entry(a)+"\n";
 for(auto&t:templates())o+="template\t"+t.id+"\t"+esc(t.name)+"\t"+std::to_string(t.fade_in_ms)+"\t"+std::to_string(t.fade_out_ms)+"\t"+std::to_string(t.delay_ms)+"\t"+std::to_string(t.follow_ms)+"\t"+std::to_string(t.attr_class)+"\t"+std::to_string(t.attr_delay_ms)+"\t"+std::to_string(t.attr_fade_ms)+"\t"+std::to_string(t.tracking)+"\t"+std::to_string(t.trigger)+"\t"+(t.block_cue?"1":"0")+"\t"+(t.mib?"1":"0")+"\t"+join(t.tags,",")+"\n";
 o+="order\t"+join(order_,",")+"\n";return o;}
bool Registry::import_data(std::string_view encoded,std::string*e){Registry tmp;ImportResult r;
 if(!tmp.import_policy(encoded,ImportPolicy::Reject,&r,e))return false;*this=std::move(tmp);return true;}
bool Registry::import_policy(std::string_view encoded,ImportPolicy policy,ImportResult*result,std::string*e){
 auto lines=split(std::string(encoded),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-CUEDEPTH-2"&&lines[0]!="LUMEN-CUEDEPTH-1"))
  return fail(e,"header codec cuedepth non valido");
 Registry incoming;std::vector<std::string>in_order;
 for(std::size_t i=1;i<lines.size();++i){if(lines[i].empty())continue;auto f=split(lines[i],'\t');
  if(f[0]=="cue"){auto a=decode_entry(lines[i],e);if(!a)return false;
   if(incoming.items_.count(a->id))return fail(e,"cue timing duplicato in import: "+a->id);
   incoming.items_[a->id]=*a;incoming.order_.push_back(a->id);}
  else if(f[0]=="template"){if(f.size()!=15)return fail(e,"riga template non valida");
   TimingTemplate t;t.id=f[1];t.name=unesc(f[2]);
   if(!parse_int(f[3],t.fade_in_ms)||!parse_int(f[4],t.fade_out_ms)||!parse_int(f[5],t.delay_ms)
     ||!parse_int(f[6],t.follow_ms)||!parse_int(f[7],t.attr_class)||!parse_int(f[8],t.attr_delay_ms)
     ||!parse_int(f[9],t.attr_fade_ms)||!parse_int(f[10],t.tracking)||!parse_int(f[11],t.trigger))
    return fail(e,"parametri template non validi");
   t.block_cue=f[12]=="1";t.mib=f[13]=="1";if(!f[14].empty())t.tags=split(f[14],',');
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
  else if(policy==ImportPolicy::Reject)return fail(e,"cue timing gia' esistente: "+a.id);
  else if(policy==ImportPolicy::SkipExisting)++r.skipped;
  else if(policy==ImportPolicy::ReplaceUnlocked){if(it->second.locked)++r.skipped;else{it->second=a;++r.replaced;}}
  else{std::string nid=a.id+"-import";int n=2;while(merged.items_.count(nid))nid=a.id+"-import"+std::to_string(n++);
   CueTiming q=a;q.id=nid;q.locked=false;merged.items_[nid]=q;merged.order_.push_back(nid);++r.renamed;}}
 *this=std::move(merged);if(result)*result=r;return true;}
std::string signature(const CueTiming&a){return std::to_string(a.list_no)+":"+std::to_string(a.cue_x100)+":"+std::to_string(a.part)+":"+std::to_string(a.fade_in_ms)+":"+std::to_string(a.attr_class)+":"+std::to_string(a.tracking);}
Proposal propose(const Registry&reg,const Request&req,const TeachFeedback&teach){
 Proposal out;std::string purpose=lower(trim(req.purpose));int energy=std::clamp(req.energy,0,100);
 struct Base{int fin,fout,delay,follow,attr,adelay,afade,tracking,trigger;bool block,mib;const char*why;};
 Base b{3000,3000,0,-1,0,0,0,0,0,false,false,"custom: crossfade 3s tracking GO"};int purpose_score=20;
 auto has=[&](const char*k){return purpose.find(k)!=std::string::npos;};
 bool want_part=false;
 if(has("blackout")||has("buio")){b={500,500,0,-1,1,0,500,2,0,true,false,"blackout: intensity 0.5s block cue"};purpose_score=40;}
 else if(has("opening")||has("apertura")||has("fade-in")||has("fade in")){b={8000,5000,0,-1,0,0,0,0,0,false,false,"opening: fade-in lento 8s"};purpose_score=40;}
 else if(has("crossfade")||has("dissolvenza")){b={4000,4000,0,-1,2,500,3500,0,0,false,false,"crossfade: colore ritardato per-attributo"};purpose_score=40;}
 else if(has("follow")||has("segue")||has("auto")){b={2000,2000,0,4000,0,0,0,0,1,false,false,"follow: trigger follow 4s"};purpose_score=40;}
 else if(has("part")||has("parte")){b={1500,1500,1000,-1,3,1000,1500,0,0,false,false,"part cue: posizione delay 1s"};purpose_score=40;want_part=true;}
 else if(has("mib")||has("move-in-black")||has("movimento")){b={0,0,0,-1,3,0,0,1,0,false,true,"MIB: posizione al buio fade 0 cue-only"};purpose_score=40;}
 else if(has("house")||has("sala")||has("teatro")){b={5000,5000,0,-1,1,0,5000,2,0,true,false,"house: intensity 5s block"};purpose_score=40;}
 else if(has("party")||has("club")||has("energia")){b={800,800,0,1600,2,0,800,0,1,false,false,"party: colore rapido follow (no strobe)"};purpose_score=40;}
 CueTiming a;
 int scale=std::clamp(150-energy,50,150); // energia alta = fade piu rapido
 a.fade_in_ms=std::clamp(b.fin*scale/100,0,30000);a.fade_out_ms=std::clamp(b.fout*scale/100,0,30000);
 a.delay_ms=b.delay;a.follow_ms=b.follow;a.attr_class=b.attr;a.attr_delay_ms=b.adelay;
 a.attr_fade_ms=b.afade;a.tracking=b.tracking;a.trigger=b.trigger;a.block_cue=b.block;a.mib=b.mib;
 bool ok=false;a.tags=norm_tags(req.tags,&ok);if(!ok)a.tags.clear();if(a.tags.empty())a.tags={"ai"};
 a.favorite=req.favorite;
 std::set<std::tuple<int,int,int>>used;int max_cue=0;int max_part=-1;
 for(auto&q:reg.entries()){used.insert({q.list_no,q.cue_x100,q.part});
  if(q.list_no==1){max_cue=std::max(max_cue,q.cue_x100);}}
 for(auto&q:reg.entries())if(q.list_no==1&&q.cue_x100==max_cue)max_part=std::max(max_part,q.part);
 std::string base_id="ai-"+(purpose.empty()?std::string("custom"):purpose.substr(0,24));
 for(auto&c:base_id)if(!std::islower((unsigned char)c)&&!std::isdigit((unsigned char)c))c='-';
 int variant=int(teach.rejected)+1;
 for(;;){a.id=base_id+"-"+std::to_string(variant);
  a.name="AI "+(purpose.empty()?std::string("custom"):purpose)+" "+std::to_string(variant);
  a.list_no=1;
  if(want_part&&max_cue>0){a.cue_x100=max_cue;a.part=max_part+variant;}
  else{a.cue_x100=max_cue+100*variant;a.part=0;}
  bool rejected=std::find(teach.rejected_signatures.begin(),teach.rejected_signatures.end(),signature(a))!=teach.rejected_signatures.end();
  if(!rejected&&!reg.find(a.id)&&!used.count({a.list_no,a.cue_x100,a.part}))break;if(++variant>50)break;}
 a.note="proposta AI deterministica locale";
 std::string err;out.valid=Registry::validate(a,&err);out.entry=a;
 int tag_score=int(std::min<std::size_t>(20,reg.favorite_tag_hits(a.tags)*5));
 int ideal=std::clamp(15000-energy*120,1000,15000);
 int energy_fit=20-std::abs(a.fade_in_ms-ideal)/750;
 out.score=std::clamp(purpose_score+tag_score+std::max(0,energy_fit),0,100);
 out.rationale=std::string(b.why)+"; energia "+std::to_string(energy);
 out.explain="purpose="+(purpose.empty()?std::string("custom"):purpose)+" score="+std::to_string(out.score)
  +" (purpose "+std::to_string(purpose_score)+" + favorite-tag "+std::to_string(tag_score)
  +" + energy-fit "+std::to_string(std::max(0,energy_fit))+") L"+std::to_string(a.list_no)
  +" Q"+std::to_string(a.cue_x100)+"p"+std::to_string(a.part)+" fade="+std::to_string(a.fade_in_ms)
  +"ms envelope: fade cappato 30s, nessuna cue eseguita, output bloccato TX OFF"
  +(out.valid?"":" INVALID: "+err);return out;}
std::string preview(const Registry&reg,const CueTiming&a){std::string err;
 if(!Registry::validate(a,&err))return "invalid: "+err;std::string o="valid";bool has_base=a.part==0;
 if(reg.find(a.id))o+="; duplicate-id: "+a.id;
 for(auto&q:reg.entries()){if(lower(q.name)==lower(a.name)&&q.id!=a.id)o+="; duplicate-name: "+q.id;
  if(q.list_no==a.list_no&&q.cue_x100==a.cue_x100&&q.part==a.part&&q.id!=a.id)o+="; cue-part-collision: "+q.id;
  if(q.list_no==a.list_no&&q.cue_x100==a.cue_x100&&q.part==0)has_base=true;}
 if(a.part>0&&!has_base)o+="; part-without-base-warning";
 if(a.fade_in_ms>120000)o+="; long-fade-warning: fade>120s fuori envelope AI";
 if(a.trigger==1&&a.follow_ms<0)o+="; follow-without-time-warning";
 o+="; envelope ok, nessuna cue eseguita, output bloccato TX OFF";return o;}
} // namespace lumen::cuedepth

#include "lumen/engine/execdepth.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <unordered_set>
namespace lumen::engine::execdepth {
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
bool params_ok(int page,int slot,int seq,int pri,int fader,int button,int excl,std::string*e){
 if(page<1||page>64)return fail(e,"page fuori range 1..64");
 if(slot<1||slot>64)return fail(e,"slot fuori range 1..64");
 if(seq<0||seq>9999)return fail(e,"sequence fuori range 0..9999");
 if(pri<-100||pri>100)return fail(e,"priority fuori range -100..100");
 if(fader<0||fader>7)return fail(e,"fader_mode fuori range 0..7");
 if(button<0||button>9)return fail(e,"button_mode fuori range 0..9");
 if(excl<0||excl>64)return fail(e,"exclusive_group fuori range 0..64");
 return true;}
} // namespace
bool Registry::validate(const Assignment&a,std::string*e){
 if(!slug_ok(a.id))return fail(e,"id assignment non valido (slug minuscolo): "+a.id);
 if(trim(a.name).empty()||a.name.size()>96)return fail(e,"nome assignment vuoto/troppo lungo");
 if(!params_ok(a.page,a.slot,a.sequence_id,a.priority,a.fader_mode,a.button_mode,a.exclusive_group,e))return false;
 bool ok=false;norm_tags(a.tags,&ok);if(!ok)return fail(e,"tag assignment non validi");
 if(a.note.size()>512)return fail(e,"nota troppo lunga");return true;}
bool Registry::put(Assignment a,std::string*e){bool ok=false;a.tags=norm_tags(a.tags,&ok);a.name=trim(a.name);
 if(!validate(a,e))return false;auto it=items_.find(a.id);
 if(it!=items_.end()&&it->second.locked)return fail(e,"assignment bloccato: "+a.id+" (sblocca esplicitamente)");
 if(it==items_.end())order_.push_back(a.id);items_[a.id]=std::move(a);return true;}
std::optional<Assignment> Registry::find(std::string_view id)const{auto it=items_.find(id);return it==items_.end()?std::nullopt:std::optional<Assignment>(it->second);}
bool Registry::erase(std::string_view id,std::string*e){auto it=items_.find(id);
 if(it==items_.end())return fail(e,"assignment non trovato: "+std::string(id));
 if(it->second.locked)return fail(e,"assignment bloccato: "+std::string(id));
 items_.erase(it);order_.erase(std::remove(order_.begin(),order_.end(),std::string(id)),order_.end());return true;}
bool Registry::put_template(BankTemplate t,std::string*e){bool ok=false;t.tags=norm_tags(t.tags,&ok);t.name=trim(t.name);
 if(!slug_ok(t.id))return fail(e,"id template non valido: "+t.id);
 if(t.name.empty()||t.name.size()>96)return fail(e,"nome template vuoto/troppo lungo");
 if(!ok)return fail(e,"tag template non validi");
 if(!params_ok(1,1,t.sequence_id,t.priority,t.fader_mode,t.button_mode,t.exclusive_group,e))return false;
 templates_[t.id]=std::move(t);return true;}
std::optional<BankTemplate> Registry::find_template(std::string_view id)const{auto it=templates_.find(id);return it==templates_.end()?std::nullopt:std::optional<BankTemplate>(it->second);}
bool Registry::erase_template(std::string_view id,std::string*e){if(!templates_.erase(std::string(id)))return fail(e,"template non trovato: "+std::string(id));return true;}
bool Registry::apply_template(std::string_view aid,std::string_view tid,std::string*e){
 auto a=find(aid);if(!a)return fail(e,"assignment non trovato: "+std::string(aid));
 auto t=find_template(tid);if(!t)return fail(e,"template non trovato: "+std::string(tid));
 if(a->locked)return fail(e,"assignment bloccato: "+std::string(aid));
 a->sequence_id=t->sequence_id;a->priority=t->priority;a->fader_mode=t->fader_mode;a->button_mode=t->button_mode;
 a->fixed=t->fixed;a->kill_protect=t->kill_protect;a->exclusive_group=t->exclusive_group;a->tags=t->tags;
 items_[a->id]=*a;return true;}
bool Registry::add_template_from(std::string tid,std::string name,std::string_view aid,std::string*e){
 auto a=find(aid);if(!a)return fail(e,"assignment non trovato: "+std::string(aid));
 if(templates_.count(tid))return fail(e,"template gia' esistente: "+tid);
 return put_template({tid,name,a->sequence_id,a->priority,a->fader_mode,a->button_mode,a->fixed,a->kill_protect,a->exclusive_group,a->tags},e);}
bool Registry::rename_template(std::string_view tid,std::string name,std::string*e){
 auto t=find_template(tid);if(!t)return fail(e,"template non trovato: "+std::string(tid));t->name=name;return put_template(*t,e);}
bool Registry::instantiate_template(std::string_view tid,std::string aid,std::string name,int page,int slot,Assignment*created,std::string*e){
 auto t=find_template(tid);if(!t)return fail(e,"template non trovato: "+std::string(tid));
 if(items_.count(aid))return fail(e,"assignment gia' esistente: "+aid);
 Assignment a;a.id=aid;a.name=name;a.page=page;a.slot=slot;a.sequence_id=t->sequence_id;a.priority=t->priority;
 a.fader_mode=t->fader_mode;a.button_mode=t->button_mode;a.fixed=t->fixed;a.kill_protect=t->kill_protect;
 a.exclusive_group=t->exclusive_group;a.tags=t->tags;
 if(!put(a,e))return false;if(created)*created=a;return true;}
std::vector<Assignment> Registry::assignments()const{std::vector<Assignment>o;o.reserve(order_.size());for(auto&id:order_){auto a=find(id);if(a)o.push_back(*a);}return o;}
std::vector<BankTemplate> Registry::templates()const{std::vector<BankTemplate>o;for(auto&[k,v]:templates_)o.push_back(v);return o;}
std::vector<Assignment> Registry::search(const Filter&f,Sort sort,bool asc)const{
 std::vector<Assignment>o;std::string text=lower(trim(f.text)),tag=lower(trim(f.tag));
 for(auto&a:assignments()){if(f.page>=0&&a.page!=f.page)continue;
  if(f.favorites_only&&!a.favorite)continue;if(f.locked_only&&!a.locked)continue;
  if(!tag.empty()&&std::find(a.tags.begin(),a.tags.end(),tag)==a.tags.end())continue;
  if(!text.empty()){std::string hay=lower(a.id+" "+a.name+" "+join(a.tags," ")+" "+a.note);
   if(hay.find(text)==std::string::npos)continue;}o.push_back(a);}
 if(sort!=Sort::registry)std::stable_sort(o.begin(),o.end(),[&](const Assignment&a,const Assignment&b){bool lt=false;
   switch(sort){case Sort::name:lt=lower(a.name)<lower(b.name);break;
    case Sort::page_slot:lt=(a.page!=b.page)?a.page<b.page:a.slot<b.slot;break;
    case Sort::priority:lt=a.priority<b.priority;break;
    case Sort::favorite:lt=(a.favorite!=b.favorite)?a.favorite:a.id<b.id;break;
    default:lt=a.id<b.id;}return asc?lt:!lt&&!(a.id==b.id);});
 else if(!asc)std::reverse(o.begin(),o.end());return o;}
bool Registry::set_locked(std::string_view id,bool v,std::string*e){auto it=items_.find(id);
 if(it==items_.end())return fail(e,"assignment non trovato: "+std::string(id));it->second.locked=v;return true;}
bool Registry::set_favorite(std::string_view id,bool v,std::string*e){auto it=items_.find(id);
 if(it==items_.end())return fail(e,"assignment non trovato: "+std::string(id));
 if(it->second.locked)return fail(e,"assignment bloccato: "+std::string(id));it->second.favorite=v;return true;}
bool Registry::set_note(std::string_view id,std::string note,std::string*e){auto it=items_.find(id);
 if(it==items_.end())return fail(e,"assignment non trovato: "+std::string(id));
 if(it->second.locked)return fail(e,"assignment bloccato: "+std::string(id));
 if(note.size()>512)return fail(e,"nota troppo lunga");it->second.note=std::move(note);return true;}
bool Registry::move(std::string_view id,std::size_t idx,std::string*e){auto a=find(id);
 if(!a)return fail(e,"assignment non trovato: "+std::string(id));
 if(a->locked)return fail(e,"assignment bloccato: "+std::string(id));
 auto it=std::find(order_.begin(),order_.end(),std::string(id));order_.erase(it);
 idx=std::min(idx,order_.size());order_.insert(order_.begin()+(long)idx,std::string(id));return true;}
bool Registry::rename_id(std::string_view id,std::string nid,std::string*e){auto a=find(id);
 if(!a)return fail(e,"assignment non trovato: "+std::string(id));
 if(a->locked)return fail(e,"assignment bloccato: "+std::string(id));
 if(!slug_ok(nid))return fail(e,"nuovo id non valido: "+nid);
 if(items_.count(nid))return fail(e,"assignment gia' esistente: "+nid);
 items_.erase(std::string(id));a->id=nid;items_[nid]=*a;
 std::replace(order_.begin(),order_.end(),std::string(id),nid);return true;}
std::optional<Assignment> Registry::duplicate(std::string_view id,std::string nid,std::string*e){
 auto a=find(id);if(!a){fail(e,"assignment non trovato: "+std::string(id));return std::nullopt;}
 if(items_.count(nid)){fail(e,"assignment gia' esistente: "+nid);return std::nullopt;}
 std::set<std::pair<int,int>> used;for(auto&q:assignments())used.insert({q.page,q.slot});
 int page=a->page,slot=a->slot;
 do{++slot;if(slot>64){slot=1;++page;}}while(page<=64&&used.count({page,slot}));
 if(page>64){fail(e,"nessuno slot libero per duplicare");return std::nullopt;}
 a->id=nid;a->locked=false;a->name+=" copia";a->page=page;a->slot=slot;
 if(!put(*a,e))return std::nullopt;return a;}
BatchResult Registry::batch(const std::vector<std::string>&ids,std::string_view op,std::string_view value_text,int value_int,std::string*e){
 BatchResult r;static const std::set<std::string>ops{"delete","add-tag","remove-tag","prefix-name","favorite","lock","set-priority","shift-page"};
 if(!ops.count(std::string(op))){fail(e,"operazione batch sconosciuta: "+std::string(op));return r;}
 if(op=="set-priority"&&(value_int<-100||value_int>100)){fail(e,"priority fuori range -100..100");return r;}
 if(op=="shift-page"&&(value_int<-63||value_int>63||value_int==0)){fail(e,"shift-page fuori range -63..63 !=0");return r;}
 std::string tag=lower(trim(std::string(value_text)));bool tag_ok=true;
 if(op=="add-tag"||op=="remove-tag")norm_tags({tag},&tag_ok);
 if(!tag_ok||((op=="add-tag"||op=="remove-tag")&&tag.empty())){fail(e,"tag batch non valido");return r;}
 r.valid=true;
 for(auto&id:ids){auto it=items_.find(id);if(it==items_.end()){++r.missing;continue;}Assignment&a=it->second;
  if(op=="lock"){bool v=value_int!=0;if(a.locked==v)++r.skipped;else{a.locked=v;++r.changed;}continue;}
  if(a.locked){++r.locked;continue;}
  if(op=="delete"){erase(id);++r.changed;}
  else if(op=="add-tag"){if(std::find(a.tags.begin(),a.tags.end(),tag)!=a.tags.end()||a.tags.size()>=16)++r.skipped;else{a.tags.push_back(tag);++r.changed;}}
  else if(op=="remove-tag"){auto t=std::find(a.tags.begin(),a.tags.end(),tag);if(t==a.tags.end())++r.skipped;else{a.tags.erase(t);++r.changed;}}
  else if(op=="prefix-name"){std::string n=std::string(value_text)+a.name;if(trim(std::string(value_text)).empty()||n.size()>96)++r.skipped;else{a.name=n;++r.changed;}}
  else if(op=="favorite"){bool v=value_int!=0;if(a.favorite==v)++r.skipped;else{a.favorite=v;++r.changed;}}
  else if(op=="set-priority"){if(a.priority==value_int)++r.skipped;else{a.priority=value_int;++r.changed;}}
  else if(op=="shift-page"){int np=a.page+value_int;if(np<1||np>64)++r.skipped;else{a.page=np;++r.changed;}}}
 return r;}
Stats Registry::stats()const{Stats s;s.assignments=items_.size();s.templates=templates_.size();
 std::map<std::string,int>names;std::map<std::pair<int,int>,std::string>cells;std::set<int>pages;
 for(auto&a:assignments()){s.locked+=a.locked;s.favorites+=a.favorite;++names[lower(a.name)];pages.insert(a.page);
  if(a.tags.empty())s.diagnostics.push_back("untagged: "+a.id);
  if(a.sequence_id==0&&a.fader_mode!=5&&a.fader_mode!=6)s.diagnostics.push_back("unassigned-sequence: "+a.id);
  if(a.priority>=50)s.diagnostics.push_back("super-priority: "+a.id+" pri="+std::to_string(a.priority)+" (avviso envelope)");
  auto cell=std::make_pair(a.page,a.slot);auto it=cells.find(cell);
  if(it!=cells.end())s.diagnostics.push_back("page-slot-collision: p"+std::to_string(a.page)+"s"+std::to_string(a.slot)+" "+it->second+"/"+a.id);
  else cells[cell]=a.id;}
 for(auto&[n,c]:names)if(c>1)s.diagnostics.push_back("duplicate-name: "+n);
 s.pages=pages.size();s.issue_count=s.diagnostics.size();return s;}
std::size_t Registry::favorite_tag_hits(const std::vector<std::string>&tags)const{std::size_t n=0;
 for(auto&a:assignments())if(a.favorite)for(auto&t:tags)if(std::find(a.tags.begin(),a.tags.end(),lower(trim(t)))!=a.tags.end())++n;return n;}
std::optional<std::string> Registry::report(int format,std::string*e)const{
 if(format<0||format>2){fail(e,"formato report non valido 0..2");return std::nullopt;}
 auto st=stats();std::string o;
 if(format==1)o="id,name,page,slot,sequence,priority,fader,button,fixed,kill_protect,exclusive,tags,locked,favorite\n";
 else if(format==2)o="# Executor assignment report (S13.01, TX OFF)\n\n| id | name | page | slot | seq | pri | tags | locked | favorite |\n|---|---|---|---|---|---|---|---|---|\n";
 else o="Executor assignment report S13.01 (output bloccato, TX OFF)\nassignments="+std::to_string(st.assignments)
   +" templates="+std::to_string(st.templates)+" pages="+std::to_string(st.pages)+" locked="+std::to_string(st.locked)
   +" favorites="+std::to_string(st.favorites)+" issues="+std::to_string(st.issue_count)+"\n";
 for(auto&a:assignments()){
  if(format==1)o+=a.id+","+a.name+","+std::to_string(a.page)+","+std::to_string(a.slot)+","+std::to_string(a.sequence_id)+","+std::to_string(a.priority)+","+std::to_string(a.fader_mode)+","+std::to_string(a.button_mode)+","+(a.fixed?"1":"0")+","+(a.kill_protect?"1":"0")+","+std::to_string(a.exclusive_group)+","+join(a.tags,";")+","+(a.locked?"1":"0")+","+(a.favorite?"1":"0")+"\n";
  else if(format==2)o+="| "+a.id+" | "+a.name+" | "+std::to_string(a.page)+" | "+std::to_string(a.slot)+" | "+std::to_string(a.sequence_id)+" | "+std::to_string(a.priority)+" | "+join(a.tags,";")+" | "+(a.locked?"yes":"no")+" | "+(a.favorite?"yes":"no")+" |\n";
  else o+="- "+a.id+" "+a.name+" p"+std::to_string(a.page)+"s"+std::to_string(a.slot)+" seq="+std::to_string(a.sequence_id)+" pri="+std::to_string(a.priority)+" tags="+join(a.tags,",")+(a.locked?" locked":"")+(a.favorite?" favorite":"")+"\n";}
 for(auto&d:st.diagnostics)o+=(format==1?"# ":"")+d+"\n";return o;}
std::string Registry::encode_assignment(const Assignment&a){
 return "assignment\t"+a.id+"\t"+esc(a.name)+"\t"+std::to_string(a.page)+"\t"+std::to_string(a.slot)
  +"\t"+std::to_string(a.sequence_id)+"\t"+std::to_string(a.priority)+"\t"+std::to_string(a.fader_mode)
  +"\t"+std::to_string(a.button_mode)+"\t"+(a.fixed?"1":"0")+"\t"+(a.kill_protect?"1":"0")
  +"\t"+std::to_string(a.exclusive_group)+"\t"+join(a.tags,",")+"\t"+(a.locked?"1":"0")
  +"\t"+(a.favorite?"1":"0")+"\t"+esc(a.note);}
std::optional<Assignment> Registry::decode_assignment(std::string_view line,std::string*e){
 auto f=split(std::string(line),'\t');
 if((f.size()!=16&&f.size()!=13)||f[0]!="assignment"){fail(e,"riga assignment non valida");return std::nullopt;}
 Assignment a;a.id=f[1];a.name=unesc(f[2]);
 if(!parse_int(f[3],a.page)||!parse_int(f[4],a.slot)||!parse_int(f[5],a.sequence_id)||!parse_int(f[6],a.priority)
   ||!parse_int(f[7],a.fader_mode)||!parse_int(f[8],a.button_mode)||!parse_int(f[11],a.exclusive_group))
  {fail(e,"parametri assignment non validi");return std::nullopt;}
 a.fixed=f[9]=="1";a.kill_protect=f[10]=="1";
 if(!f[12].empty())a.tags=split(f[12],',');
 if(f.size()==16){a.locked=f[13]=="1";a.favorite=f[14]=="1";a.note=unesc(f[15]);}
 bool ok=false;a.tags=norm_tags(a.tags,&ok);
 if(!validate(a,e))return std::nullopt;return a;}
std::string Registry::export_data()const{std::string o;o.reserve(64+items_.size()*96);o="LUMEN-EXECDEPTH-2\n";
 for(auto&a:assignments())o+=encode_assignment(a)+"\n";
 for(auto&t:templates())o+="template\t"+t.id+"\t"+esc(t.name)+"\t"+std::to_string(t.sequence_id)+"\t"+std::to_string(t.priority)+"\t"+std::to_string(t.fader_mode)+"\t"+std::to_string(t.button_mode)+"\t"+(t.fixed?"1":"0")+"\t"+(t.kill_protect?"1":"0")+"\t"+std::to_string(t.exclusive_group)+"\t"+join(t.tags,",")+"\n";
 o+="order\t"+join(order_,",")+"\n";return o;}
bool Registry::import_data(std::string_view encoded,std::string*e){Registry tmp;ImportResult r;
 if(!tmp.import_policy(encoded,ImportPolicy::Reject,&r,e))return false;*this=std::move(tmp);return true;}
bool Registry::import_policy(std::string_view encoded,ImportPolicy policy,ImportResult*result,std::string*e){
 auto lines=split(std::string(encoded),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-EXECDEPTH-2"&&lines[0]!="LUMEN-EXECDEPTH-1"))
  return fail(e,"header codec execdepth non valido");
 Registry incoming;std::vector<std::string>in_order;
 for(std::size_t i=1;i<lines.size();++i){if(lines[i].empty())continue;auto f=split(lines[i],'\t');
  if(f[0]=="assignment"){auto a=decode_assignment(lines[i],e);if(!a)return false;
   if(incoming.items_.count(a->id))return fail(e,"assignment duplicato in import: "+a->id);
   incoming.items_[a->id]=*a;incoming.order_.push_back(a->id);}
  else if(f[0]=="template"){if(f.size()!=11)return fail(e,"riga template non valida");
   BankTemplate t;t.id=f[1];t.name=unesc(f[2]);
   if(!parse_int(f[3],t.sequence_id)||!parse_int(f[4],t.priority)||!parse_int(f[5],t.fader_mode)||!parse_int(f[6],t.button_mode)||!parse_int(f[9],t.exclusive_group))
    return fail(e,"parametri template non validi");
   t.fixed=f[7]=="1";t.kill_protect=f[8]=="1";if(!f[10].empty())t.tags=split(f[10],',');
   if(!incoming.put_template(t,e))return false;}
  else if(f[0]=="order"&&f.size()==2){if(!f[1].empty())in_order=split(f[1],',');}
  else return fail(e,"riga codec sconosciuta: "+f[0]);}
 if(!in_order.empty()){std::vector<std::string>ord;std::unordered_set<std::string>seen;
  for(auto&id:in_order)if(incoming.items_.count(id)&&seen.insert(id).second)ord.push_back(id);
  for(auto&id:incoming.order_)if(seen.insert(id).second)ord.push_back(id);incoming.order_=ord;}
 Registry merged=*this;ImportResult r;r.valid=true;
 for(auto&t:incoming.templates())if(!merged.templates_.count(t.id))merged.templates_[t.id]=t;
 for(auto&a:incoming.assignments()){auto it=merged.items_.find(a.id);
  if(it==merged.items_.end()){merged.items_[a.id]=a;merged.order_.push_back(a.id);++r.added;}
  else if(policy==ImportPolicy::Reject)return fail(e,"assignment gia' esistente: "+a.id);
  else if(policy==ImportPolicy::SkipExisting)++r.skipped;
  else if(policy==ImportPolicy::ReplaceUnlocked){if(it->second.locked)++r.skipped;else{it->second=a;++r.replaced;}}
  else{std::string nid=a.id+"-import";int n=2;while(merged.items_.count(nid))nid=a.id+"-import"+std::to_string(n++);
   Assignment q=a;q.id=nid;q.locked=false;merged.items_[nid]=q;merged.order_.push_back(nid);++r.renamed;}}
 *this=std::move(merged);if(result)*result=r;return true;}
std::string signature(const Assignment&a){return std::to_string(a.page)+":"+std::to_string(a.slot)+":"+std::to_string(a.priority)+":"+std::to_string(a.fader_mode)+":"+std::to_string(a.button_mode);}
Proposal propose(const Registry&reg,const Request&req,const TeachFeedback&teach){
 Proposal out;std::string purpose=lower(trim(req.purpose));int energy=std::clamp(req.energy,0,100);
 struct Base{int pri,fader,button;bool fixed,kill;int excl;const char*why;};
 Base b{0,0,0,false,false,0,"custom: master/go normale"};int purpose_score=20;
 auto has=[&](const char*k){return purpose.find(k)!=std::string::npos;};
 if(has("main")||has("principale")){b={20,0,0,true,true,0,"main: fixed+kill-protect pri high"};purpose_score=40;}
 else if(has("chase")||has("insegu")){b={0,3,0,false,false,1,"chase: fader speed, gruppo esclusivo 1"};purpose_score=40;}
 else if(has("fx")||has("effett")){b={0,2,1,false,false,2,"fx: temp/toggle gruppo esclusivo 2"};purpose_score=40;}
 else if(has("wash")||has("colore")||has("color")){b={0,0,0,false,false,0,"wash: master/go"};purpose_score=40;}
 else if(has("beam")||has("spot")){b={0,0,2,false,false,3,"beam: master/flash gruppo esclusivo 3"};purpose_score=40;}
 else if(has("house")||has("sala")||has("teatro")){b={20,0,1,true,true,0,"house: fixed toggle pri high"};purpose_score=40;}
 else if(has("inhibit")||has("limite")){b={20,5,1,true,true,0,"inhibit: limitatore fixed (seq 0 ammessa)"};purpose_score=40;}
 else if(has("party")||has("club")||has("energia")){b={0,2,2,false,false,2,"party: temp/flash"};purpose_score=40;}
 Assignment a;a.priority=std::clamp(b.pri+(energy-50)/10,-20,20);a.fader_mode=b.fader;a.button_mode=b.button;
 a.fixed=b.fixed;a.kill_protect=b.kill;a.exclusive_group=b.excl;
 bool ok=false;a.tags=norm_tags(req.tags,&ok);if(!ok)a.tags.clear();if(a.tags.empty())a.tags={"ai"};
 a.favorite=req.favorite;
 std::set<std::pair<int,int>>used;int max_seq=0;
 for(auto&q:reg.assignments()){used.insert({q.page,q.slot});max_seq=std::max(max_seq,q.sequence_id);}
 a.sequence_id=(a.fader_mode==5)?0:max_seq+1;
 std::string base_id="ai-"+(purpose.empty()?std::string("custom"):purpose.substr(0,24));
 for(auto&c:base_id)if(!std::islower((unsigned char)c)&&!std::isdigit((unsigned char)c))c='-';
 int variant=int(teach.rejected)+1;
 for(;;){a.id=base_id+"-"+std::to_string(variant);
  a.name="AI "+(purpose.empty()?std::string("custom"):purpose)+" "+std::to_string(variant);
  int page=1,slot=1;int skip=variant-1;
  while(page<=64&&(used.count({page,slot})||skip>0)){if(!used.count({page,slot})&&skip>0)--skip;
   ++slot;if(slot>64){slot=1;++page;}}
  a.page=std::min(page,64);a.slot=slot;
  bool rejected=std::find(teach.rejected_signatures.begin(),teach.rejected_signatures.end(),signature(a))!=teach.rejected_signatures.end();
  if(!rejected&&!reg.find(a.id))break;if(++variant>50)break;}
 a.note="proposta AI deterministica locale";
 std::string err;out.valid=Registry::validate(a,&err);out.assignment=a;
 int tag_score=int(std::min<std::size_t>(20,reg.favorite_tag_hits(a.tags)*5));
 int energy_fit=20-std::abs(energy-(a.priority+20)*100/40)/5;
 out.score=std::clamp(purpose_score+tag_score+std::max(0,energy_fit),0,100);
 out.rationale=std::string(b.why)+"; energia "+std::to_string(energy);
 out.explain="purpose="+(purpose.empty()?std::string("custom"):purpose)+" score="+std::to_string(out.score)
  +" (purpose "+std::to_string(purpose_score)+" + favorite-tag "+std::to_string(tag_score)
  +" + energy-fit "+std::to_string(std::max(0,energy_fit))+") p"+std::to_string(a.page)+"s"+std::to_string(a.slot)
  +" pri="+std::to_string(a.priority)+" envelope: priority cappata -20..20, primo slot libero, output bloccato TX OFF"
  +(out.valid?"":" INVALID: "+err);return out;}
std::string preview(const Registry&reg,const Assignment&a){std::string err;
 if(!Registry::validate(a,&err))return "invalid: "+err;std::string o="valid";
 if(reg.find(a.id))o+="; duplicate-id: "+a.id;
 for(auto&q:reg.assignments()){if(lower(q.name)==lower(a.name)&&q.id!=a.id)o+="; duplicate-name: "+q.id;
  if(q.page==a.page&&q.slot==a.slot&&q.id!=a.id)o+="; page-slot-collision: "+q.id;}
 if(a.priority>=50)o+="; super-priority-warning: pri>=50 fuori envelope AI";
 o+="; envelope ok, output bloccato TX OFF";return o;}
} // namespace lumen::engine::execdepth

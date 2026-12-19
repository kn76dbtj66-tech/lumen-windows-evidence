#include "lumen/scheddepth/scheddepth.hpp"
#include "lumen/engine2/frame_scheduler.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
namespace lumen::scheddepth {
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
bool policy_ok(std::string_view p){return p=="skip"||p=="burst"||p=="clamp";}
std::string line_of(const Profile&x){std::ostringstream o;
 o<<"profile "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.policy)<<' '<<x.rate_millihz
  <<' '<<x.universes<<' '<<x.phase_us<<' '<<x.budget_pct<<' '<<x.max_burst
  <<' '<<x.jitter_budget_us<<' '<<x.cost_us<<' '<<(x.locked?1:0)<<' '<<(x.favorite?1:0)
  <<' '<<esc(tags_str(x))<<' '<<esc(x.note);return o.str();}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?9u:15u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.policy=unesc(t[i++]);
 x.rate_millihz=std::stoi(t[i++]);x.universes=std::stoi(t[i++]);
 x.phase_us=std::stoi(t[i++]);x.budget_pct=std::stoi(t[i++]);x.max_burst=std::stoi(t[i++]);
 if(!v1){x.jitter_budget_us=std::stoi(t[i++]);x.cost_us=std::stoi(t[i++]);
  x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
  auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
  x.note=unesc(t[i++]);}
 return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.policy+"|"
 +std::to_string(x.rate_millihz)+"|"+std::to_string(x.universes)
 +"|"+std::to_string(x.budget_pct)+"|"+std::to_string(x.cost_us);}
} // namespace
Stats stats(const Profile&x){Stats s;
 s.rate_hz=x.rate_millihz/1000.0;
 s.period_us=s.rate_hz>0?1000000.0/s.rate_hz:0;
 s.budget_us=s.period_us*x.budget_pct/100.0;
 s.headroom_us=s.budget_us-x.cost_us;
 s.load_pct=s.budget_us>0?100.0*x.cost_us/s.budget_us:0;
 s.slots_per_sec=double(x.universes)*512.0*s.rate_hz;
 s.over_budget=x.cost_us>s.budget_us;
 s.rate_over_dmx=s.rate_hz>44.0;  // full 512-slot DMX512 ceiling ~44Hz
 s.jitter_tight=x.jitter_budget_us>s.period_us/2;
 double sc=100;
 if(s.over_budget)sc-=45; else if(s.load_pct>80)sc-=18; else if(s.load_pct>60)sc-=8;
 if(s.jitter_tight)sc-=20;
 if(s.rate_over_dmx)sc-=10;
 if(x.policy=="burst"&&x.max_burst>8)sc-=10;
 if(x.phase_us>s.period_us)sc-=8;
 s.score=int(std::clamp(std::lround(sc),0L,100L));
 s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
 return s;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!policy_ok(x.policy))return fail(e,"policy sconosciuta (skip/burst/clamp)");
 if(x.rate_millihz<1000||x.rate_millihz>240000)
  return fail(e,"rate fuori range 1..240 Hz");
 if(x.universes<1||x.universes>64)return fail(e,"universi fuori range 1..64");
 if(x.phase_us<0||x.phase_us>100000)return fail(e,"fase fuori range 0..100000us");
 if(x.budget_pct<10||x.budget_pct>100)return fail(e,"budget fuori range 10..100%");
 if(x.max_burst<1||x.max_burst>32)return fail(e,"max burst fuori range 1..32");
 if(x.jitter_budget_us<0||x.jitter_budget_us>50000)
  return fail(e,"jitter budget fuori range 0..50000us");
 if(x.cost_us<0||x.cost_us>100000)return fail(e,"costo fuori range 0..100000us");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
SimResult simulate(const Profile&x,int frames){
 SimResult r;std::string e;if(!validate(x,&e)||frames<1)return r;
 engine2::SchedulerConfig cfg;cfg.rateHz=x.rate_millihz/1000.0;
 cfg.policy=x.policy=="burst"?engine2::CatchUpPolicy::Burst
           :x.policy=="clamp"?engine2::CatchUpPolicy::ClampPhase
                             :engine2::CatchUpPolicy::Skip;
 cfg.maxBurst=x.max_burst;cfg.phaseOffsetNs=engine2::Ns(x.phase_us)*1000;
 cfg.budgetFraction=x.budget_pct/100.0;
 engine2::FrameScheduler fs;if(!fs.configure(cfg,0))return r;
 const engine2::Ns period=fs.periodNs();
 const engine2::Ns jit=engine2::Ns(x.jitter_budget_us)*1000;
 std::array<engine2::FrameTicket,40> out{};
 for(int i=1;i<=frames;i++){
  engine2::Ns now=engine2::Ns(x.phase_us)*1000+period*i;
  // Deterministic jitter pattern + periodic stall (3 periods late).
  switch(i%4){case 1:now+=jit/2;break;case 2:now+=jit/4;break;
              case 3:now+=jit;break;default:break;}
  if(i%97==0)now+=period*3;
  fs.advance(now,out);
  fs.recordFrameCost(engine2::Ns(x.cost_us)*1000);
 }
 auto st=fs.stats();
 r.issued=(long long)st.issued;r.skipped=(long long)st.skipped;
 r.late=(long long)st.lateFrames;
 r.max_lateness_us=st.maxLatenessNs/1000.0;
 r.mean_lateness_us=st.meanLatenessNs/1000.0;
 r.jitter_stddev_us=st.jitterStdDevNs/1000.0;
 r.quality=st.quality==engine2::QualityHint::Full?"full"
          :st.quality==engine2::QualityHint::ReducedVisuals?"reduced":"minimal";
 return r;}
Registry::Registry(){
 Profile a;a.id="sched-dmx40";a.name="DMX 40Hz skip";a.policy="skip";
 a.rate_millihz=40000;a.universes=8;a.budget_pct=80;a.jitter_budget_us=1000;
 a.cost_us=800;a.favorite=true;a.tags={"concert","dmx"};
 a.note="seed etichettato demo";
 Profile b;b.id="sched-artnet44";b.name="Art-Net 44Hz clamp";b.policy="clamp";
 b.rate_millihz=44000;b.universes=32;b.budget_pct=80;b.jitter_budget_us=800;
 b.cost_us=1500;b.tags={"broadcast","artnet"};
 Profile c;c.id="sched-led60";c.name="LED 60Hz burst";c.policy="burst";
 c.rate_millihz=60000;c.universes=16;c.max_burst=2;c.jitter_budget_us=500;
 c.cost_us=600;c.tags={"club","led"};
 profiles_={a,b,c};
 Profile t=a;t.id="tpl-concert";t.name="Concert 40Hz";templates_.push_back(t);
 t=b;t.id="tpl-broadcast";t.name="Broadcast 44Hz";templates_.push_back(t);
 t=c;t.id="tpl-club";t.name="Club LED 60Hz";templates_.push_back(t);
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
  else if(op=="rate"){int v=std::clamp(q->rate_millihz+num,1000,240000);
      ok=v!=q->rate_millihz;q->rate_millihz=v;}
  else if(op=="universes"){int v=std::clamp(q->universes+num,1,64);
      ok=v!=q->universes;q->universes=v;}
  else if(op=="budget"){int v=std::clamp(q->budget_pct+num,10,100);
      ok=v!=q->budget_pct;q->budget_pct=v;}
  else if(op=="cost"){int v=std::clamp(q->cost_us+num,0,100000);
      ok=v!=q->cost_us;q->cost_us=v;}
  else if(op=="jitter"){int v=std::clamp(q->jitter_budget_us+num,0,50000);
      ok=v!=q->jitter_budget_us;q->jitter_budget_us=v;}
  else if(op=="policy"){ok=policy_ok(arg)&&q->policy!=arg;
      if(ok)q->policy=std::string(arg);}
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
   std::string hay=lower(x.id+" "+x.name+" "+x.policy+" "+tags_str(x)+" "
                         +x.note+" "+std::to_string(x.rate_millihz/1000));
   if(hay.find(needle)==std::string::npos)continue;}
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=st.rate_hz;break;case 2:k=st.load_pct;break;
    case 3:k=st.score;break;case 4:k=o[i].universes;break;
    case 5:k=st.slots_per_sec;break;default:k=0;}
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
  if(s.over_budget)o.push_back(x.id+": costo oltre budget frame");
  else if(s.load_pct>80)o.push_back(x.id+": carico budget >80%");
  if(s.rate_over_dmx)o.push_back(x.id+": rate >44Hz (oltre ceiling DMX512 pieno)");
  if(s.jitter_tight)o.push_back(x.id+": jitter budget > meta periodo");
  if(x.policy=="burst"&&x.max_burst>8)o.push_back(x.id+": burst cap alto (>8)");
  if(x.phase_us>s.period_us)o.push_back(x.id+": fase oltre un periodo");
  if(x.cost_us==0)o.push_back(x.id+": costo stimato 0 (non misurato)");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,policy,rate_hz,universes,period_us,budget_us,cost_us,load_pct,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | policy | rate Hz | universes | load % | grade |\n|---|---|---|---|---|---|---|\n";
 else o<<"FRAME SCHEDULER REPORT (registry, intent only, virtual frames, TX OFF)\n";
 for(auto&x:profiles_){auto s=stats(x);char buf[768];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%.3f,%d,%.0f,%.0f,%d,%.1f,%d,%s,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.policy.c_str(),s.rate_hz,x.universes,
   s.period_us,s.budget_us,x.cost_us,s.load_pct,s.score,s.grade.c_str(),
   x.locked?1:0,x.favorite?1:0,tags_str(x).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %.1f | %d | %.1f | %s |\n",
   x.id.c_str(),x.name.c_str(),x.policy.c_str(),s.rate_hz,x.universes,
   s.load_pct,s.grade.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s policy=%s rate=%.1fHz uni=%d period=%.0fus budget=%.0fus cost=%dus load=%.1f%% score=%d%s jitter<=%dus%s%s\n",
   x.id.c_str(),x.name.c_str(),x.policy.c_str(),s.rate_hz,x.universes,
   s.period_us,s.budget_us,x.cost_us,s.load_pct,s.score,s.grade.c_str(),
   x.jitter_budget_us,x.locked?" locked":"",s.over_budget?" OVER-BUDGET":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-SCHED-2\n";
 o<<"safety txOff=1 intentOnly=1 virtualFrames=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-SCHED-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-SCHED-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-SCHED-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-SCHED-2"))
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
 o<<"profiles="<<profiles_.size()<<" templates="<<templates_.size()<<" txOff=1";
 for(auto&x:profiles_){auto s=stats(x);
  o<<"\n"<<x.id<<" policy "<<x.policy<<" rate "<<s.rate_hz<<"Hz uni "<<x.universes
   <<" load "<<s.load_pct<<"% grade "<<s.grade<<(s.over_budget?" over-budget":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*policy;int rate,uni,budget,burst,jitter,cost;};
 static const Base bases[]={
  {"concert","skip",40000,8,80,3,1000,800},
  {"theatre","clamp",40000,4,70,3,1500,600},
  {"club","burst",60000,16,80,2,500,600},
  {"broadcast","clamp",50000,32,80,3,800,1500},
  {"corporate","skip",30000,4,70,3,2000,400},
  {"worship","skip",40000,6,75,3,1200,700},
  {"custom","skip",40000,8,80,3,1000,800}};
 const Base* bs=&bases[6];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" scheduler";x.policy=bs->policy;
  x.rate_millihz=std::clamp(bs->rate+variant*1000,1000,240000);
  x.universes=std::clamp(bs->uni+variant,1,64);
  x.budget_pct=bs->budget;x.max_burst=bs->burst;
  x.jitter_budget_us=std::max(0,bs->jitter-variant*50);
  x.cost_us=std::clamp(bs->cost+energy*4,0,100000);
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.note="proposta AI deterministica, simulazione virtuale da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&t:x.tags)if(std::find(q.tags.begin(),q.tags.end(),t)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  if(stats(x).over_budget)score-=25;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "policy/rate scopo + tag preferiti + fit budget/jitter"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 auto sim=simulate(p.profile,240);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.over_budget?" over-budget":"")
  <<" policy "<<p.profile.policy<<" rate "<<s.rate_hz<<"Hz uni "<<p.profile.universes
  <<" load "<<s.load_pct<<"% grade "<<s.grade
  <<" sim issued "<<sim.issued<<" skipped "<<sim.skipped<<" late "<<sim.late
  <<" score "<<p.score<<" txOff=1";return o.str();}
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
  <<" envelope=rate 1..240Hz, universi 1..64, budget 10..100%, simulazione virtuale, intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 if(stats(*q).over_budget)return fail(e,"profilo oltre budget: intent rifiutato");
 staged_=std::string(id);log("stage-intent");return true;}
bool Registry::request_output(bool on,std::string*e)const{
 if(on)return fail(e,"output bloccato: demo mode, TX OFF (interlock)");
 return true;}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{std::ostringstream o;
 auto rows=search(text,sort_idx,desc,tag,fav,locked);
 o<<"{\"txOff\":true,\"count\":"<<profiles_.size()<<",\"shown\":"<<rows.size()
  <<",\"staged\":\""<<jesc(staged_)<<"\",\"profiles\":[";
 for(size_t i=0;i<rows.size();i++){auto&x=rows[i];auto s=stats(x);
  auto sim=simulate(x,240);if(i)o<<',';
  o<<"{\"id\":\""<<jesc(x.id)<<"\",\"name\":\""<<jesc(x.name)<<"\",\"policy\":\""
   <<jesc(x.policy)<<"\",\"rateMilliHz\":"<<x.rate_millihz
   <<",\"rateHz\":"<<s.rate_hz<<",\"universes\":"<<x.universes
   <<",\"phaseUs\":"<<x.phase_us<<",\"budgetPct\":"<<x.budget_pct
   <<",\"maxBurst\":"<<x.max_burst<<",\"jitterUs\":"<<x.jitter_budget_us
   <<",\"costUs\":"<<x.cost_us
   <<",\"locked\":"<<(x.locked?"true":"false")
   <<",\"favorite\":"<<(x.favorite?"true":"false")<<",\"note\":\""<<jesc(x.note)
   <<"\",\"tags\":[";
  for(size_t k=0;k<x.tags.size();k++){if(k)o<<',';o<<'"'<<jesc(x.tags[k])<<'"';}
  o<<"],\"periodUs\":"<<s.period_us<<",\"budgetUs\":"<<s.budget_us
   <<",\"loadPct\":"<<s.load_pct<<",\"score\":"<<s.score
   <<",\"grade\":\""<<s.grade<<"\",\"slotsPerSec\":"<<s.slots_per_sec
   <<",\"overBudget\":"<<(s.over_budget?"true":"false")
   <<",\"simIssued\":"<<sim.issued<<",\"simSkipped\":"<<sim.skipped
   <<",\"simLate\":"<<sim.late<<",\"simJitterUs\":"<<sim.jitter_stddev_us
   <<",\"simQuality\":\""<<sim.quality<<"\"}";}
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
} // namespace lumen::scheddepth

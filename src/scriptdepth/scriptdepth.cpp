#include "lumen/scriptdepth/scriptdepth.hpp"
#include "lumen/scripting/scripting.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::scriptdepth {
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
std::string jesc(std::string_view s){std::string o;char b[8];for(unsigned char c:s){
 if(c=='"'||c=='\\'){o+='\\';o+=char(c);}
 else if(c=='\n')o+="\\n";else if(c=='\t')o+="\\t";else if(c=='\r')o+="\\r";
 else if(c<0x20){std::snprintf(b,sizeof b,"\\u%04x",c);o+=b;}else o+=char(c);}return o;}
std::string tags_str(const Profile&x){std::string o;for(size_t i=0;i<x.tags.size();i++){if(i)o+=",";o+=x.tags[i];}return o;}
bool fail(std::string*e,const char*m){if(e)*e=m;return false;}
bool mode_ok(std::string_view k){return k=="intent"||k=="suggest"
 ||k=="preview"||k=="audit";}
bool capability_ok(std::string_view k){return k=="demo-safe"||k=="locked-down"
 ||k=="intent-only"||k=="suggest-preview";}
const int kStepBudget[]={250,500,1000,2000,5000,10000,15000,30000};
bool step_budget_ok(int r){for(int v:kStepBudget)if(v==r)return true;return false;}
int snap_step_budget(int r,int steps){int i=2;for(int k=0;k<8;k++)if(kStepBudget[k]==r)i=k;
 return kStepBudget[std::clamp(i+steps,0,7)];}
std::string line_of(const Profile&x){std::ostringstream o;
 o<<"profile "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.mode)<<' '<<esc(x.capability_policy)
  <<' '<<x.variable_cap<<' '<<x.step_budget<<' '<<x.source_limit_lines<<' '<<x.nesting_max
  <<' '<<x.error_cap<<' '<<x.intent_cap<<' '<<x.string_cap
  <<' '<<x.builtin_count<<' '<<x.cpu_load_pct<<' '<<x.complexity_pct
  <<' '<<x.confidence_pct<<' '<<x.permissions_flag<<' '<<x.runtime_present
  <<' '<<x.deterministic_flag<<' '<<x.output_enabled
  <<' '<<(x.locked?1:0)<<' '<<(x.favorite?1:0)
  <<' '<<esc(tags_str(x))<<' '<<esc(x.note)<<' '<<esc(x.source);return o.str();}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:23u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.mode=unesc(t[i++]);
 if(v1){x.variable_cap=std::stoi(t[i++]);x.step_budget=std::stoi(t[i++]);
  x.source_limit_lines=std::stoi(t[i++]);x.nesting_max=std::stoi(t[i++]);return true;}
 x.capability_policy=unesc(t[i++]);x.variable_cap=std::stoi(t[i++]);
 x.step_budget=std::stoi(t[i++]);x.source_limit_lines=std::stoi(t[i++]);
 x.nesting_max=std::stoi(t[i++]);x.error_cap=std::stoi(t[i++]);
 x.intent_cap=std::stoi(t[i++]);x.string_cap=std::stoi(t[i++]);
 x.builtin_count=std::stoi(t[i++]);x.cpu_load_pct=std::stoi(t[i++]);
 x.complexity_pct=std::stoi(t[i++]);x.confidence_pct=std::stoi(t[i++]);
 x.permissions_flag=std::stoi(t[i++]);x.runtime_present=std::stoi(t[i++]);
 x.deterministic_flag=std::stoi(t[i++]);x.output_enabled=std::stoi(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);if(i<t.size())x.source=unesc(t[i++]);return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.mode+"|"+x.capability_policy
 +"|"+std::to_string(x.variable_cap)+"|"+std::to_string(x.step_budget)
 +"|"+std::to_string(x.source_limit_lines)+"|"+std::to_string(x.nesting_max)
 +"|"+std::to_string(x.deterministic_flag)+"|"+x.source;}
} // namespace
Stats stats(const Profile&x){
 static std::unordered_map<std::string,Stats> cache;
 std::string key=x.mode+"|"+x.capability_policy+"|"+std::to_string(x.variable_cap)
  +"|"+std::to_string(x.step_budget)+"|"+std::to_string(x.source_limit_lines)
  +"|"+std::to_string(x.nesting_max)+"|"+std::to_string(x.error_cap)
  +"|"+std::to_string(x.intent_cap)+"|"+std::to_string(x.string_cap)
  +"|"+std::to_string(x.builtin_count)+"|"+std::to_string(x.cpu_load_pct)
  +"|"+std::to_string(x.complexity_pct)+"|"+std::to_string(x.confidence_pct)
  +"|"+std::to_string(x.permissions_flag)+"|"+std::to_string(x.runtime_present)
  +"|"+std::to_string(x.deterministic_flag)+"|"+std::to_string(x.output_enabled)
  +"|"+x.source;
 auto hit=cache.find(key);if(hit!=cache.end())return hit->second;
 Stats s;s.active=x.capability_policy;
 // Real sandbox run of the declared snippet (lumen::scripting):
 // lexer/parser/runner with step budget and capability policy.
 // Transmit/laser/file/network are never grantable in scripting.
 s.awaiting_runtime=x.runtime_present==0;
 s.source_bytes=int(x.source.size());
 auto lexed=scripting::lex(x.source);
 s.token_count=int(lexed.tokens.size())-1;
 int max_string=0,lines=1;
 for(auto&t:lexed.tokens)if(t.kind==scripting::TokenKind::String)
  max_string=std::max(max_string,int(t.text.size()));
 for(char c:x.source)if(c=='\n')lines++;
 auto parsed=scripting::parse_script(x.source);
 std::function<int(const std::vector<scripting::Statement>&)> nodes=
  [&](const std::vector<scripting::Statement>&v){int n=0;
   for(auto&st:v){n+=1+int(st.body.size());if(!st.body.empty())n+=nodes(st.body)-int(st.body.size());}
   return n;};
 std::function<int(const std::vector<scripting::Statement>&,int)> depth=
  [&](const std::vector<scripting::Statement>&v,int d){int m=d;
   for(auto&st:v){if(st.kind==scripting::StatementKind::Repeat)
    m=std::max(m,depth(st.body,d+1));}return m;};
 s.ast_nodes=parsed.ok()?nodes(parsed.program.statements):0;
 int nesting=parsed.ok()?depth(parsed.program.statements,0):0;
 scripting::RunOptions opt;
 opt.step_budget=std::size_t(std::max(0,x.step_budget));
 opt.permissions=(x.permissions_flag!=0&&x.capability_policy!="locked-down")
  ?scripting::Permissions::demo_safe():scripting::Permissions{};
 scripting::ExecutionResult run;
 if(parsed.ok()&&!s.awaiting_runtime)run=scripting::run(parsed.program,opt);
 s.steps_used=int(run.steps);
 s.variable_count=int(run.variables.size());
 s.intent_count=int(run.intents.size());
 int errors=int(parsed.errors.size())+int(run.errors.size());
 bool wants_intent=x.source.find("intent(")!=std::string::npos;
 s.permission_blocked=wants_intent&&(x.permissions_flag==0
  ||x.capability_policy=="locked-down");
 bool caps_ok=s.variable_count<=x.variable_cap&&s.intent_count<=x.intent_cap
  &&nesting<=x.nesting_max&&max_string<=x.string_cap
  &&lines<=x.source_limit_lines&&errors<=x.error_cap;
 s.budget_pct=x.step_budget>0?int(std::clamp(std::lround(
  100.0*s.steps_used/x.step_budget),0L,100L)):100;
 s.degraded=!parsed.ok()||(parsed.ok()&&!s.awaiting_runtime&&!run.ok)||!caps_ok||s.budget_pct>80||x.cpu_load_pct>65
  ||x.source.empty();
 s.run_latency_us=int(std::lround((200.0+s.steps_used*2.0+s.token_count*5.0)
  *(100+std::clamp(x.cpu_load_pct,0,100)+std::clamp(x.complexity_pct,0,100))/100.0));
 s.load_pct=std::clamp(x.cpu_load_pct+s.budget_pct/4
  +(s.run_latency_us>10000?10:0),0,100);
 s.valid=s.run_ok=parsed.ok()&&run.ok&&!s.awaiting_runtime&&!s.permission_blocked
  &&caps_ok&&!x.source.empty();
 s.safety_ok=s.run_ok&&x.output_enabled==0&&x.permissions_flag!=0
  &&x.builtin_count>=1&&x.confidence_pct>=50&&s.run_latency_us<=10000
  &&x.mode!="audit";
 s.state=s.permission_blocked?"permission-blocked"
  :s.awaiting_runtime?"awaiting-runtime"
  :!parsed.ok()?"parse-error":s.degraded?"degraded":"ready";
 s.code=s.awaiting_runtime?"no-runtime"
  :s.permission_blocked?"no-permission"
  :!parsed.ok()?"parse-error":s.degraded?"caps-exceeded":"sandbox-only";
 s.warnings=errors;
 if(s.degraded)s.warnings++;
 if(s.budget_pct>80)s.warnings++;
 if(s.run_latency_us>10000)s.warnings++;
 if(x.complexity_pct>85)s.warnings++;
 if(x.builtin_count==0)s.warnings++;
 if(x.cpu_load_pct>65)s.warnings++;
 if(x.deterministic_flag==0)s.warnings++;
 if(x.capability_policy=="locked-down")s.warnings++;
 if(nesting>x.nesting_max)s.warnings++;
 if(s.intent_count==0&&x.mode!="audit")s.warnings++;
 double sc=100;
 if(s.permission_blocked)sc-=55;
 if(s.awaiting_runtime)sc-=45;
 if(!parsed.ok())sc-=40;
 if(s.degraded)sc-=10;
 if(s.budget_pct>80)sc-=10;else if(s.budget_pct>50)sc-=5;
 if(s.run_latency_us>10000)sc-=15;else if(s.run_latency_us>5000)sc-=5;
 if(x.confidence_pct<50)sc-=12;
 if(x.complexity_pct>85)sc-=10;else if(x.complexity_pct>70)sc-=5;
 if(x.builtin_count==0)sc-=4;
 if(!s.safety_ok)sc-=20;
 sc-=std::min(15,s.warnings*3);
 s.score=int(std::clamp(std::lround(sc),0L,100L));
 s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,s);return s;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!mode_ok(x.mode))return fail(e,"mode sconosciuta (intent/suggest/preview/audit)");
 if(!capability_ok(x.capability_policy))
  return fail(e,"capability sconosciuta (demo-safe/intent-only/suggest-preview/locked-down)");
 if(x.variable_cap<1||x.variable_cap>64)return fail(e,"variable cap fuori range 1..64");
 if(!step_budget_ok(x.step_budget))
  return fail(e,"step budget fuori set dichiarato (250,500,1000,2000,5000,10000,15000,30000)");
 if(x.source_limit_lines<5||x.source_limit_lines>300)
  return fail(e,"source limit fuori range 5..300 righe");
 if(x.nesting_max<1||x.nesting_max>4)return fail(e,"nesting max fuori range 1..4");
 if(x.error_cap<0||x.error_cap>7)return fail(e,"error cap fuori range 0..7");
 if(x.intent_cap<1||x.intent_cap>64
    ||(x.intent_cap&(x.intent_cap-1))!=0)
  return fail(e,"intent cap fuori range 1..64 o non potenza di due");
 if(x.string_cap<1||x.string_cap>60)return fail(e,"string cap fuori range 1..60");
 if(x.builtin_count<0||x.builtin_count>8)return fail(e,"builtin count fuori range 0..8");
 if(x.source.size()>8192)return fail(e,"source oltre 8192 caratteri nel modello registry");
 if(x.cpu_load_pct<0||x.cpu_load_pct>80)return fail(e,"carico cpu simulato fuori range 0..80");
 if(x.complexity_pct<0||x.complexity_pct>100)return fail(e,"complessita dichiarata fuori range 0..100");
 if(x.confidence_pct<0||x.confidence_pct>100)
  return fail(e,"confidenza dichiarata fuori range 0..100");
 if((x.permissions_flag!=0&&x.permissions_flag!=1)
    ||(x.runtime_present!=0&&x.runtime_present!=1)
    ||(x.deterministic_flag!=0&&x.deterministic_flag!=1))
  return fail(e,"flag permissions/runtime/deterministic devono essere 0|1");
 if((x.mode=="suggest"||x.mode=="preview")
    &&x.capability_policy!="demo-safe"&&x.capability_policy!="suggest-preview")
  return fail(e,"suggest/preview richiede capability demo-safe o suggest-preview");
 if(x.mode=="audit"&&x.nesting_max>2)
  return fail(e,"audit: nesting max 2 nel modello registry");
 if(x.capability_policy=="locked-down"&&x.variable_cap>16)
  return fail(e,"locked-down: variable cap max 16 nel modello registry");
 if(x.deterministic_flag==1&&x.permissions_flag==0)
  return fail(e,"deterministic dichiarato richiede permissions nel modello registry");
 if(x.output_enabled!=0)
  return fail(e,"output_enabled deve restare 0 (TX OFF interlock)");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="script-intent-concert";a.name="Concerto intent level";
 a.mode="intent";a.capability_policy="demo-safe";a.variable_cap=16;a.step_budget=1000;
 a.source_limit_lines=30;a.nesting_max=2;a.error_cap=3;a.intent_cap=8;
 a.string_cap=16;a.builtin_count=3;a.cpu_load_pct=2;
 a.complexity_pct=35;a.confidence_pct=90;
 a.source="let level = 40; repeat 2 { level = level + 5; } intent(\"level\", level);";
 a.favorite=true;a.tags={"concert","intent"};
 a.note="seed etichettato demo, sandbox intent only nessun output";
 Profile b;b.id="script-suggest-theatre";b.name="Teatro suggest cue";
 b.mode="suggest";b.capability_policy="suggest-preview";b.variable_cap=24;b.step_budget=2000;
 b.source_limit_lines=60;b.nesting_max=3;b.error_cap=4;b.intent_cap=16;
 b.string_cap=24;b.builtin_count=4;b.cpu_load_pct=3;
 b.complexity_pct=45;b.confidence_pct=88;
 b.source="let cue = 1; intent(\"cue\", cue); intent(\"note\", \"intro\");";
 b.tags={"theatre","suggest"};
 Profile c;c.id="script-audit-club";c.name="Club audit locked";
 c.mode="audit";c.capability_policy="locked-down";c.variable_cap=8;c.step_budget=500;
 c.source_limit_lines=15;c.nesting_max=1;c.error_cap=2;c.intent_cap=4;
 c.string_cap=12;c.builtin_count=1;c.cpu_load_pct=8;
 c.deterministic_flag=0;c.complexity_pct=55;c.confidence_pct=70;
 c.source="let n = 0; repeat 3 { n = n + 1; }";
 c.tags={"club","audit"};
 profiles_={a,b,c};
 Profile tt=a;tt.id="tpl-concert";tt.name="Concert script";templates_.push_back(tt);
 tt=b;tt.id="tpl-theatre";tt.name="Theatre script";templates_.push_back(tt);
 tt=c;tt.id="tpl-club";tt.name="Club script";templates_.push_back(tt);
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
  auto delta=[&](int&field,int lo,int hi){int v=std::clamp(field+num,lo,hi);
      ok=v!=field;field=v;};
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
  else if(op=="variablecap")delta(q->variable_cap,1,64);
  else if(op=="stepbudget"){int v=snap_step_budget(q->step_budget,num);
      ok=v!=q->step_budget;q->step_budget=v;}
  else if(op=="sourcelines")delta(q->source_limit_lines,5,300);
  else if(op=="nesting")delta(q->nesting_max,1,4);
  else if(op=="errorcap")delta(q->error_cap,0,7);
  else if(op=="intentcap"){int v=q->intent_cap;for(int k=0;k<num;k++)v*=2;for(int k=0;k<-num;k++)v/=2;v=std::clamp(v,1,64);ok=v!=q->intent_cap;q->intent_cap=v;}
  else if(op=="stringcap")delta(q->string_cap,1,60);
  else if(op=="builtins")delta(q->builtin_count,0,8);
  else if(op=="cpuload")delta(q->cpu_load_pct,0,80);
  else if(op=="complexity")delta(q->complexity_pct,0,100);
  else if(op=="confidence")delta(q->confidence_pct,0,100);
  else if(op=="mode"){Profile cand=*q;cand.mode=std::string(arg);
      ok=mode_ok(arg)&&q->mode!=arg&&validate(cand);
      if(ok)q->mode=std::string(arg);}
  else if(op=="capability"){Profile cand=*q;cand.capability_policy=std::string(arg);
      ok=capability_ok(arg)&&q->capability_policy!=arg&&validate(cand);
      if(ok)q->capability_policy=std::string(arg);}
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
   std::string hay=lower(x.id+" "+x.name+" "+x.mode+" "+x.capability_policy+" "
                         +tags_str(x)+" "+x.note);
   if(hay.find(needle)==std::string::npos)continue;}
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].variable_cap;break;case 2:k=st.intent_count;break;
    case 3:k=st.score;break;case 4:k=o[i].step_budget;break;
    case 5:k=st.run_latency_us;break;default:k=0;}
   keys.emplace_back(k,i);}
  std::sort(keys.begin(),keys.end(),[&](auto&a,auto&b){
   return desc?a.first>b.first:a.first<b.first;});
  std::vector<Profile> sorted;sorted.reserve(o.size());
  for(auto&k:keys)sorted.push_back(o[k.second]);
  o=std::move(sorted);}
 else if(desc)std::reverse(o.begin(),o.end());
 return o;}
std::vector<std::string> Registry::diagnostics()const{std::vector<std::string>o;
 std::set<std::string> names;std::set<std::string> combos;
 for(auto&x:profiles_){auto s=stats(x);
  if(s.permission_blocked)o.push_back(x.id+": permessi non dichiarati o locked-down con intent (intent bloccato)");
  if(s.awaiting_runtime)o.push_back(x.id+": nessun runtime sandbox (awaiting-runtime)");
  if(s.degraded)o.push_back(x.id+": run degradato (parse/caps/budget sandbox)");
  if(x.step_budget>10000)o.push_back(x.id+": step budget >10000 (run lungo)");
  if(x.source.empty())o.push_back(x.id+": source vuota");
  if(s.intent_count==0&&x.mode!="audit")o.push_back(x.id+": nessun intent prodotto");
  if(s.run_latency_us>10000)o.push_back(x.id+": latenza run stimata >10ms");
  if(s.budget_pct>80)o.push_back(x.id+": step budget usato >80%");
  if(x.complexity_pct>85)o.push_back(x.id+": complessita dichiarata >85%");
  if(x.builtin_count==0)o.push_back(x.id+": nessun builtin dichiarato");
  if(x.confidence_pct<50)o.push_back(x.id+": confidenza <50% (stage bloccato)");
  if(!s.safety_ok)o.push_back(x.id+": safety gate sandbox non verificato");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");
  if(!combos.insert(x.mode+"/"+x.capability_policy+"/"+std::to_string(x.variable_cap)).second)
   o.push_back(x.id+": combo mode/capability/variable-cap duplicata nel registry");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,mode,capability,variable_cap,step_budget,source_limit_lines,nesting_max,error_cap,intent_cap,state,active,intent_count,degraded,awaiting_runtime,run_ok,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | mode | variable_cap | state | grade |\n|---|---|---|---|---|---|\n";
 else o<<"SCRIPTDEPTH REPORT (registry, intent only, sandbox run, "
         "no output, TX OFF)\n";
 for(auto&x:profiles_){auto s=stats(x);char buf[1024];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%s,%d,%d,%d,%d,%d,%d,%s,%s,%d,%d,%d,%d,%d,%s,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.mode.c_str(),x.capability_policy.c_str(),
   x.variable_cap,x.step_budget,x.source_limit_lines,x.nesting_max,x.error_cap,
   x.intent_cap,s.state.c_str(),s.active.c_str(),
   s.intent_count,s.degraded?1:0,s.awaiting_runtime?1:0,
   s.run_ok?1:0,s.score,s.grade.c_str(),
   x.locked?1:0,x.favorite?1:0,tags_str(x).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %d | %s | %s |\n",
   x.id.c_str(),x.name.c_str(),x.mode.c_str(),x.variable_cap,
   s.state.c_str(),s.grade.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s mode=%s capability=%s varcap%d stepbudget=%d sourcelines=%d nesting=%d errorcap=%d intentcap=%d state=%s active=%s intent_count=%d degraded=%d awaitingRuntime=%d runOk=%d score=%d%s%s%s\n",
   x.id.c_str(),x.name.c_str(),x.mode.c_str(),x.capability_policy.c_str(),
   x.variable_cap,x.step_budget,x.source_limit_lines,x.nesting_max,x.error_cap,
   x.intent_cap,s.state.c_str(),s.active.c_str(),
   s.intent_count,s.degraded?1:0,s.awaiting_runtime?1:0,
   s.run_ok?1:0,s.score,s.grade.c_str(),
   x.locked?" locked":"",s.permission_blocked?" PERMISSION-BLOCKED":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-SCRIPTDEPTH-2\n";
 o<<"safety txOff=1 intentOnly=1 sandboxOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-SCRIPTDEPTH-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-SCRIPTDEPTH-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-SCRIPTDEPTH-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-SCRIPTDEPTH-2"))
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
  <<" sandboxOnly=1 txOff=1";
 for(auto&x:profiles_){auto s=stats(x);
  o<<"\n"<<x.id<<" mode "<<x.mode<<" varcap"<<x.variable_cap
   <<" state "<<s.state<<" capability_policy "<<s.active
   <<" intent_count "<<s.intent_count<<" degraded "<<(s.degraded?1:0)
   <<" grade "<<s.grade<<(s.permission_blocked?" permission_blocked":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*mode,*policy;int variable_cap,stepbudget,sourcelines,nesting_max;};
 static const Base bases[]={
  {"concert","intent","demo-safe",16,1000,30,2},
  {"theatre","suggest","suggest-preview",24,2000,60,3},
  {"club","audit","locked-down",8,500,15,1},
  {"broadcast","preview","suggest-preview",16,2000,45,2},
  {"corporate","intent","demo-safe",8,1000,30,1},
  {"worship","suggest","suggest-preview",16,1000,45,2},
  {"festival","preview","suggest-preview",24,2000,60,2},
  {"custom","intent","demo-safe",16,1000,30,2}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" script";x.mode=bs->mode;
  x.capability_policy=bs->policy;x.variable_cap=bs->variable_cap;
  x.step_budget=bs->stepbudget;
  x.string_cap=24;x.builtin_count=3;
  x.source_limit_lines=std::clamp(bs->sourcelines+(variant%3)*5,5,300);
  x.nesting_max=bs->nesting_max;
  x.complexity_pct=std::clamp(25+energy/2,0,100);
  x.confidence_pct=std::clamp(50+energy/3,0,100);
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.source=bs->mode==std::string("audit")?"let n = 0; repeat 2 { n = n + 1; }":"let level = 50; intent(\"level\", level);";
  x.note="proposta AI deterministica, sandbox da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&tg:x.tags)if(std::find(q.tags.begin(),q.tags.end(),tg)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(s.permission_blocked)score-=40;
  if(s.awaiting_runtime)score-=40;
  if(s.degraded)score-=15;
  if(!s.safety_ok)score-=30;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "mode/capability scopo + tag preferiti + fit budget/latenza stimata"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.permission_blocked?" permission_blocked":"")
  <<" mode "<<p.profile.mode<<" varcap"<<p.profile.variable_cap
  <<" state "<<s.state<<" capability_policy "<<s.active
  <<" intent_count "<<s.intent_count<<" degraded "<<(s.degraded?1:0)
  <<" run_ok "<<(s.run_ok?1:0)
  <<" grade "<<s.grade<<" score "<<p.score
  <<" sandboxOnly=1 txOff=1";return o.str();}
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
  <<" envelope=variable cap 1..64, step budget set dichiarato, source limit 5..300, "
    "intent/step su run sandbox reale, "
    "sandbox only (capability transmit/laser/file/network mai concedibili), "
    "intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(s.permission_blocked)return fail(e,"permessi non dichiarati o locked-down: intent rifiutato");
 if(s.awaiting_runtime)return fail(e,"nessun runtime sandbox: intent rifiutato");
 if(s.run_latency_us>10000)return fail(e,"latenza run stimata >10ms: intent rifiutato, correggi profilo");
 if(q->confidence_pct<50)return fail(e,"confidenza <50%: intent rifiutato");
 if(q->mode=="audit"||s.intent_count==0)return fail(e,"audit o nessun intent: stage rifiutato");
 if(!s.safety_ok)return fail(e,"safety gate sandbox non verificato: intent rifiutato");
 staged_=std::string(id);log("stage-intent");return true;}
bool Registry::request_output(bool on,std::string*e)const{
 if(on)return fail(e,"output bloccato: demo mode, TX OFF (interlock)");
 return true;}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{
 auto rows=search(text,sort_idx,desc,tag,fav,locked);
 std::string o;o.reserve(256+rows.size()*520);
 char buf[1280];
 std::snprintf(buf,sizeof buf,
  "{\"txOff\":true,\"sandboxOnly\":true,\"count\":%zu,\"shown\":%zu,"
  "\"staged\":\"%s\",\"profiles\":[",
  profiles_.size(),rows.size(),jesc(staged_).c_str());
 o+=buf;
 for(size_t i=0;i<rows.size();i++){auto&x=rows[i];auto s=stats(x);
  if(i)o+=',';
  std::snprintf(buf,sizeof buf,
   "{\"id\":\"%s\",\"name\":\"%s\",\"kind\":\"%s\",\"mode\":\"%s\","
   "\"capability_policy\":\"%s\",\"variable_cap\":%d,\"stepBudget\":%d,\"sourceLimitLines\":%d,"
   "\"nesting_max\":%d,\"error_cap\":%d,\"intentCap\":%d,"
   "\"stringCap\":%d,\"builtin_count\":%d,\"cpuLoadPct\":%d,\"complexityPct\":%d,\"confidencePct\":%d,"
   "\"permissionsFlag\":%d,\"runtimePresent\":%d,\"deterministicFlag\":%d,\"outputEnabled\":%d,"
   "\"locked\":%s,\"favorite\":%s,\"note\":\"%s\",\"source\":\"%s\",\"tags\":[",
   jesc(x.id).c_str(),jesc(x.name).c_str(),jesc(x.mode).c_str(),
   jesc(x.mode).c_str(),jesc(x.capability_policy).c_str(),x.variable_cap,x.step_budget,
   x.source_limit_lines,x.nesting_max,x.error_cap,x.intent_cap,
   x.string_cap,x.builtin_count,x.cpu_load_pct,x.complexity_pct,
   x.confidence_pct,x.permissions_flag,x.runtime_present,x.deterministic_flag,
   x.output_enabled,
   x.locked?"true":"false",x.favorite?"true":"false",jesc(x.note).c_str(),jesc(x.source).c_str());
  o+=buf;
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';o+='"';o+=jesc(x.tags[k]);o+='"';}
  std::snprintf(buf,sizeof buf,
   "],\"valid\":%s,\"state\":\"%s\",\"active\":\"%s\",\"code\":\"%s\","
   "\"intent_count\":%d,\"degraded\":%s,\"awaitingRuntime\":%s,"
   "\"permissionBlocked\":%s,\"runOk\":%s,\"safetyOk\":%s,\"stepsUsed\":%d,\"budgetPct\":%d,\"loadPct\":%d,\"runLatencyUs\":%d,\"sourceBytes\":%d,\"variableCount\":%d,\"tokenCount\":%d,\"astNodes\":%d,"
   "\"warnings\":%d,\"score\":%d,\"grade\":\"%s\"}",
   s.valid?"true":"false",jesc(s.state).c_str(),jesc(s.active).c_str(),
   jesc(s.code).c_str(),s.intent_count,s.degraded?"true":"false",
   s.awaiting_runtime?"true":"false",
   s.permission_blocked?"true":"false",s.run_ok?"true":"false",
   s.safety_ok?"true":"false",
   s.steps_used,s.budget_pct,s.load_pct,s.run_latency_us,s.source_bytes,
   s.variable_count,s.token_count,s.ast_nodes,
   s.warnings,s.score,s.grade.c_str());
  o+=buf;}
 o+="],\"templates\":[";
 for(size_t i=0;i<templates_.size();i++){if(i)o+=',';
  std::snprintf(buf,sizeof buf,"{\"id\":\"%s\",\"name\":\"%s\"}",
   jesc(templates_[i].id).c_str(),jesc(templates_[i].name).c_str());
  o+=buf;}
 o+="],\"savedSearches\":[";
 for(size_t i=0;i<saved_.size();i++){if(i)o+=',';o+='"';o+=jesc(saved_[i].first);o+='"';}
 o+="],\"diagnostics\":[";
 auto d=diagnostics();for(size_t i=0;i<d.size();i++){if(i)o+=',';o+='"';o+=jesc(d[i]);o+='"';}
 o+="],\"audit\":[";
 size_t start=audit_.size()>8?audit_.size()-8:0;
 for(size_t i=start;i<audit_.size();i++){if(i>start)o+=',';o+='"';o+=jesc(audit_[i]);o+='"';}
 o+="]}";return o;}
} // namespace lumen::scriptdepth

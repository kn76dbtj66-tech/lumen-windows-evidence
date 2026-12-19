#include "lumen/fxnodedepth/fxnodedepth.hpp"
#include "lumen/fx5/node_graph.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
namespace lumen::fxnodedepth {
namespace {
namespace fx = lumen::fx5::node;
std::string lower(std::string s){for(char&c:s)c=char(std::tolower((unsigned char)c));return s;}
bool has(std::string_view h,std::string_view n){
 if(n.empty())return true;
 if(n.size()>h.size())return false;
 for(size_t i=0;i+n.size()<=h.size();i++){bool ok=true;
  for(size_t k=0;k<n.size();k++)
   if(std::tolower((unsigned char)h[i+k])!=std::tolower((unsigned char)n[k])){ok=false;break;}
  if(ok)return true;} return false;}
std::string esc(std::string_view s){std::string o;o.reserve(s.size()*2);
 static const char* hex="0123456789ABCDEF";
 for(unsigned char c:s){
  if(std::isalnum(c)||c=='-'||c=='_'||c=='.')o+=char(c);
  else{o+='%';o+=hex[c>>4];o+=hex[c&15];}}return o;}
std::string unesc(std::string_view s){std::string o;o.reserve(s.size());
 auto hv=[](char c){return c>='0'&&c<='9'?c-'0':c>='A'&&c<='F'?c-'A'+10
  :c>='a'&&c<='f'?c-'a'+10:-1;};
 for(size_t i=0;i<s.size();i++){
  if(s[i]=='%'&&i+2<s.size()&&hv(s[i+1])>=0&&hv(s[i+2])>=0){
   o+=char(hv(s[i+1])*16+hv(s[i+2]));i+=2;}
  else o+=s[i];}return o;}
std::vector<std::string> split(std::string_view s,char d){std::vector<std::string>o;size_t a=0;
 while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));
 if(p==std::string_view::npos)break;
 a=p+1;}return o;}
std::string jesc(std::string_view s){std::string o;for(char c:s){if(c=='"'||c=='\\'){o+='\\';o+=c;}
 else if(c=='\n')o+="\\n";else o+=c;}return o;}
std::string tags_str(const Profile&x){std::string o;for(size_t i=0;i<x.tags.size();i++){if(i)o+=",";o+=x.tags[i];}return o;}
bool fail(std::string*e,const char*m){if(e)*e=m;return false;}
bool purpose_ok(std::string_view k){return k=="concert"||k=="theatre"||k=="club"
 ||k=="broadcast"||k=="corporate"||k=="worship"||k=="custom";}
std::string line_of(const Profile&x){std::ostringstream o;
 o<<"profile "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.purpose)<<' '<<x.fixtures
  <<' '<<x.base_address<<' '<<x.rate_x100<<' '<<x.energy<<' '<<(x.locked?1:0)
  <<' '<<(x.favorite?1:0)<<' '<<esc(tags_str(x))<<' '<<esc(x.note)<<' '<<esc(x.graph);
 return o.str();}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?5u:13u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.purpose=unesc(t[i++]);
 x.fixtures=std::stoi(t[i++]);
 if(!v1){x.base_address=std::stoi(t[i++]);x.rate_x100=std::stoi(t[i++]);
  x.energy=std::stoi(t[i++]);x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
  auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
  x.note=unesc(t[i++]);x.graph=unesc(t[i++]);}
 else x.graph=demo_graph_text();
 return true;}catch(...){return false;}}
std::string signature(const Profile&x){auto s=stats(x);
 return x.id+"|"+x.purpose+"|"+std::to_string(s.nodes)+"|"
 +std::to_string(x.fixtures)+"|"+std::to_string(x.energy)+"|"
 +std::to_string(x.rate_x100);}
// Build a purpose graph with the real fx5 API (cycle/type checked).
std::string build_graph(std::string_view purpose,int energy,int variant){
 fx::Graph g; double e=std::clamp(energy,0,100)/100.0;
 double hz=0.15+e*1.6+variant*0.07;
 if(purpose=="theatre"||purpose=="worship")hz*=0.35;
 if(purpose=="club")hz*=1.8;
 int lfo=g.addNode(fx::Kind::Lfo,"LFO dimmer");
 g.setParam(lfo,0,hz);g.setParam(lfo,1,0.25+0.45*e);g.setParam(lfo,2,0.55);
 g.setParam(lfo,3,0.5+0.5*e);
 int clamp=g.addNode(fx::Kind::Clamp,"Clamp sicuro");
 g.setParam(clamp,0,0.05);g.setParam(clamp,1,1.0);
 int dim=g.addNode(fx::Kind::Output,"Out dimmer");
 g.connect(lfo,clamp,0);g.connect(clamp,dim,0);
 int panLfo=g.addNode(fx::Kind::Lfo,"LFO pan");
 g.setParam(panLfo,0,hz*0.5);g.setParam(panLfo,1,0.15+0.3*e);
 g.setParam(panLfo,2,0.5);g.setParam(panLfo,3,0.6);
 int pan=g.addNode(fx::Kind::Output,"Out pan");
 g.setAttr(pan,fx::Attr::Pan);g.connect(panLfo,pan,0);
 if(purpose!="theatre"){
  int noise=g.addNode(fx::Kind::Noise,"Noise blu");
  g.setParam(noise,0,1.0+3*e);g.setParam(noise,1,0.35);g.setParam(noise,2,0.45);
  int blue=g.addNode(fx::Kind::Output,"Out blu");
  g.setAttr(blue,fx::Attr::Blue);g.connect(noise,blue,0);
  int red=g.addNode(fx::Kind::Constant,"Rosso base");
  g.setParam(red,0,purpose=="corporate"?0.35:0.65);
  int redOut=g.addNode(fx::Kind::Output,"Out rosso");
  g.setAttr(redOut,fx::Attr::Red);g.connect(red,redOut,0);}
 if(purpose=="club"||purpose=="concert"){
  int q=g.addNode(fx::Kind::Quantize,"Quantize tilt");
  g.setParam(q,0,0.125);
  int tiltLfo=g.addNode(fx::Kind::Lfo,"LFO tilt");
  g.setParam(tiltLfo,0,hz*0.75);g.setParam(tiltLfo,1,0.3);g.setParam(tiltLfo,2,0.5);
  int tilt=g.addNode(fx::Kind::Output,"Out tilt");
  g.setAttr(tilt,fx::Attr::Tilt);g.connect(tiltLfo,q,0);g.connect(q,tilt,0);}
 return g.save();}
} // namespace
std::string demo_graph_text(){return fx::demoGraph().save();}
Stats stats(const Profile&x){
 // Memoized: graph load+evaluate is the hot path (search sort,
 // state_json, diagnostics, report). Key covers every input.
 static std::unordered_map<std::string,Stats> cache;
 // Graph-derived stats only; preview is a fixed 32-fixture local
 // snapshot, channel overflow is computed per profile below.
 std::string key=x.graph;
 auto hit=cache.find(key);
 if(hit!=cache.end()){Stats s=hit->second;
  s.channel_overflow=x.base_address-1+x.fixtures*6>512;
  if(s.channel_overflow&&s.score>30){s.score-=30;
   s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";}
  return s;}
 Stats s; fx::Graph g;
 if(!g.load(x.graph)){s.errors=1;s.grade="F";s.summary="grafo non valido";
  if(cache.size()>20000)cache.clear();
  cache.emplace(key,s);return s;}
 s.nodes=(int)g.nodes().size();s.edges=(int)g.edges().size();
 std::set<int> kinds; std::array<int,6> attr_count{};
 for(auto&n:g.nodes()){kinds.insert((int)n.kind);
  if(n.kind==fx::Kind::Output){s.outputs++;attr_count[(size_t)n.attr]++;}}
 s.kinds=(int)kinds.size();
 for(auto&i:g.validate())(i.rfind("warn:",0)==0?s.warnings:s.errors)++;
 s.valid=g.valid();
 for(int c:attr_count)if(c>1)s.duplicate_attr=true;
 const char* names[]={"dimmer","pan","tilt","red","green","blue"};
 for(int i=0;i<6;i++)if(attr_count[i]){if(!s.driven.empty())s.driven+=",";
  s.driven+=names[i];}
 s.channel_overflow=false;  // applied per profile on return
 // Deterministic preview: 8 time samples x 32 fixtures (local).
 int fx_n=32;
 double dsum=0,psum=0,tsum=0,csum=0; s.dimmer_min=1e9; s.dimmer_max=-1e9;
 int samples=0;
 for(int ti=0;ti<8;ti++)for(int i=0;i<fx_n;i++){
  auto p=g.evaluate(ti/8.0,i,fx_n);
  dsum+=p.dimmer;psum+=p.pan;tsum+=p.tilt;
  csum+=(p.red+p.green+p.blue)/3.0;
  s.dimmer_min=std::min(s.dimmer_min,p.dimmer);
  s.dimmer_max=std::max(s.dimmer_max,p.dimmer);samples++;}
 if(samples){s.dimmer_mean=dsum/samples;s.pan_mean=psum/samples;
  s.tilt_mean=tsum/samples;s.color_mean=csum/samples;}
 std::array<unsigned char,512> uni{};
 int active=g.renderDmx(0.25,32,1,
                        std::span<unsigned char>(uni.data(),uni.size()));
 s.active_channels=active<0?0:active;
 double sc=100;
 if(!s.valid)sc-=50;
 sc-=std::min(24,s.warnings*6);
 if(s.duplicate_attr)sc-=10;
 if(s.outputs==0)sc-=40;
 if(s.nodes>64)sc-=8;
 if(s.dimmer_max>1.0||s.dimmer_min<0.0)sc-=6;  // unclamped preview hint
 s.score=int(std::clamp(std::lround(sc),0L,100L));
 s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
 std::ostringstream o;o<<s.nodes<<" nodi, "<<s.edges<<" archi, "<<s.outputs
  <<" output ["<<s.driven<<"] dimmer medio "<<s.dimmer_mean;
 s.summary=o.str();
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,s);
 s.channel_overflow=x.base_address-1+x.fixtures*6>512;
 if(s.channel_overflow&&s.score>30){s.score-=30;
  s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";}
 return s;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!purpose_ok(x.purpose))return fail(e,"purpose sconosciuto (concert/theatre/club/broadcast/corporate/worship/custom)");
 if(x.fixtures<1||x.fixtures>1000)return fail(e,"fixtures fuori range 1..1000");
 if(x.base_address<1||x.base_address>512)return fail(e,"base address fuori range 1..512");
 if(x.rate_x100<1||x.rate_x100>2000)return fail(e,"rate fuori range 0.01..20Hz");
 if(x.energy<0||x.energy>100)return fail(e,"energy fuori range 0..100");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 if(x.graph.empty())return fail(e,"grafo vuoto");
 static std::unordered_set<std::string> ok_graphs;
 if(ok_graphs.count(x.graph))return true;
 fx::Graph g;if(!g.load(x.graph))return fail(e,"grafo fx5 non valido (codec/ciclo/tipo)");
 if(g.nodes().empty()||g.nodes().size()>256)return fail(e,"nodi fuori range 1..256");
 if(g.edges().size()>512)return fail(e,"archi oltre 512");
 if(ok_graphs.size()>20000)ok_graphs.clear();
 ok_graphs.insert(x.graph);
 return true;}
Registry::Registry(){
 Profile a;a.id="fx-concert-wave";a.name="Concert wave";a.purpose="concert";
 a.graph=build_graph("concert",70,0);a.fixtures=32;a.energy=70;a.rate_x100=120;
 a.favorite=true;a.tags={"concert","wave"};a.note="seed etichettato demo, preview locale";
 Profile b;b.id="fx-theatre-soft";b.name="Theatre soft";b.purpose="theatre";
 b.graph=build_graph("theatre",35,0);b.fixtures=16;b.energy=35;b.rate_x100=40;
 b.tags={"theatre","soft"};
 Profile c;c.id="fx-club-pulse";c.name="Club pulse";c.purpose="club";
 c.graph=build_graph("club",90,0);c.fixtures=48;c.energy=90;c.rate_x100=250;
 c.tags={"club","pulse"};
 profiles_={a,b,c};
 Profile t=a;t.id="tpl-concert";t.name="Concert template";templates_.push_back(t);
 t=b;t.id="tpl-theatre";t.name="Theatre template";templates_.push_back(t);
 t=c;t.id="tpl-club";t.name="Club template";templates_.push_back(t);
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
  else if(op=="fixtures"){int v=std::clamp(q->fixtures+num,1,1000);
      ok=v!=q->fixtures;q->fixtures=v;}
  else if(op=="base"){int v=std::clamp(q->base_address+num,1,512);
      ok=v!=q->base_address;q->base_address=v;}
  else if(op=="rate"){int v=std::clamp(q->rate_x100+num,1,2000);
      ok=v!=q->rate_x100;q->rate_x100=v;}
  else if(op=="energy"){int v=std::clamp(q->energy+num,0,100);
      ok=v!=q->energy;q->energy=v;}
  else if(op=="purpose"){ok=purpose_ok(arg)&&q->purpose!=arg;
      if(ok)q->purpose=std::string(arg);}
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
   std::string hay=lower(x.id+" "+x.name+" "+x.purpose+" "+tags_str(x)+" "
                         +x.note+" "+stats(x).driven);
   if(hay.find(needle)==std::string::npos)continue;}
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=st.nodes;break;case 2:k=st.score;break;
    case 3:k=o[i].fixtures;break;case 4:k=o[i].energy;break;
    case 5:k=st.outputs;break;default:k=0;}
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
  if(!s.valid)o.push_back(x.id+": grafo non valido ("+std::to_string(s.errors)+" errori)");
  if(s.warnings>0)o.push_back(x.id+": "+std::to_string(s.warnings)+" warning grafo (input scollegati/output duplicati)");
  if(s.channel_overflow)o.push_back(x.id+": base+fixtures*6 oltre 512 canali preview");
  if(s.duplicate_attr)o.push_back(x.id+": attributo output duplicato");
  if(s.outputs==0)o.push_back(x.id+": nessun nodo Output");
  if(s.dimmer_max>1.0||s.dimmer_min<0.0)o.push_back(x.id+": preview dimmer fuori 0..1 (clamp consigliato)");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,purpose,fixtures,base,rate_hz,energy,nodes,edges,outputs,driven,dimmer_mean,active,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | purpose | nodes | outputs | dimmer | grade |\n|---|---|---|---|---|---|---|\n";
 else o<<"FX NODE-GRAPH REPORT (registry, intent only, preview locale, TX OFF)\n";
 for(auto&x:profiles_){auto s=stats(x);char buf[1024];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%d,%d,%.2f,%d,%d,%d,%d,%s,%.3f,%d,%d,%s,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.purpose.c_str(),x.fixtures,x.base_address,
   x.rate_x100/100.0,x.energy,s.nodes,s.edges,s.outputs,s.driven.c_str(),
   s.dimmer_mean,s.active_channels,s.score,s.grade.c_str(),
   x.locked?1:0,x.favorite?1:0,tags_str(x).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %d | %d | %.2f | %s |\n",
   x.id.c_str(),x.name.c_str(),x.purpose.c_str(),s.nodes,s.outputs,
   s.dimmer_mean,s.grade.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s purpose=%s fixtures=%d base=%d rate=%.2fHz energy=%d nodes=%d edges=%d outputs=%d driven=[%s] dimmer=%.3f[%.3f..%.3f] active=%d score=%d%s%s%s\n",
   x.id.c_str(),x.name.c_str(),x.purpose.c_str(),x.fixtures,x.base_address,
   x.rate_x100/100.0,x.energy,s.nodes,s.edges,s.outputs,s.driven.c_str(),
   s.dimmer_mean,s.dimmer_min,s.dimmer_max,s.active_channels,s.score,
   s.grade.c_str(),x.locked?" locked":"",
   s.channel_overflow?" CHANNEL-OVERFLOW":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-FXNODE-2\n";
 o<<"safety txOff=1 intentOnly=1 previewOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-FXNODE-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-FXNODE-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-FXNODE-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-FXNODE-2"))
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
  <<" previewOnly=1 txOff=1";
 for(auto&x:profiles_){auto s=stats(x);
  o<<"\n"<<x.id<<" purpose "<<x.purpose<<" nodes "<<s.nodes<<" outputs "
   <<s.outputs<<" driven "<<s.driven<<" dimmer "<<s.dimmer_mean
   <<" grade "<<s.grade<<(s.channel_overflow?" channel-overflow":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name;int fixtures,rate;};
 static const Base bases[]={
  {"concert",32,120},{"theatre",16,40},{"club",48,250},
  {"broadcast",24,80},{"corporate",20,60},{"worship",24,50},
  {"custom",24,100}};
 const Base* bs=&bases[6];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" graph";x.purpose=bs->name;
  x.fixtures=std::clamp(bs->fixtures+variant*4,1,1000);
  x.rate_x100=std::clamp(bs->rate+variant*10,1,2000);
  x.energy=std::clamp(energy,0,100);
  x.graph=build_graph(bs->name,x.energy,variant);
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.note="proposta AI deterministica, preview locale da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&t:x.tags)if(std::find(q.tags.begin(),q.tags.end(),t)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(s.channel_overflow)score-=25;
  if(s.warnings)score-=s.warnings*3;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "grafo scopo + tag preferiti + preview dimmer/output validi"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.channel_overflow?" channel-overflow":"")
  <<" purpose "<<p.profile.purpose<<" nodes "<<s.nodes<<" edges "<<s.edges
  <<" outputs "<<s.outputs<<" driven ["<<s.driven<<"] dimmer "<<s.dimmer_mean
  <<" active "<<s.active_channels<<" grade "<<s.grade
  <<" score "<<p.score<<" previewOnly=1 txOff=1";return o.str();}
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
  <<" envelope=fixtures 1..1000, base 1..512, rate 0.01..20Hz, grafo fx5 "
    "validato ciclo/tipo, preview locale, intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(!s.valid)return fail(e,"grafo non valido: intent rifiutato");
 if(s.channel_overflow)
  return fail(e,"base+fixtures oltre 512 canali: intent rifiutato");
 staged_=std::string(id);log("stage-intent");return true;}
bool Registry::request_output(bool on,std::string*e)const{
 if(on)return fail(e,"output bloccato: demo mode, TX OFF (interlock)");
 return true;}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{std::ostringstream o;
 auto rows=search(text,sort_idx,desc,tag,fav,locked);
 o<<"{\"txOff\":true,\"previewOnly\":true,\"count\":"<<profiles_.size()
  <<",\"shown\":"<<rows.size()
  <<",\"staged\":\""<<jesc(staged_)<<"\",\"profiles\":[";
 for(size_t i=0;i<rows.size();i++){auto&x=rows[i];auto s=stats(x);
  if(i)o<<',';
  o<<"{\"id\":\""<<jesc(x.id)<<"\",\"name\":\""<<jesc(x.name)<<"\",\"purpose\":\""
   <<jesc(x.purpose)<<"\",\"fixtures\":"<<x.fixtures
   <<",\"baseAddress\":"<<x.base_address<<",\"rateX100\":"<<x.rate_x100
   <<",\"energy\":"<<x.energy
   <<",\"locked\":"<<(x.locked?"true":"false")
   <<",\"favorite\":"<<(x.favorite?"true":"false")<<",\"note\":\""<<jesc(x.note)
   <<"\",\"tags\":[";
  for(size_t k=0;k<x.tags.size();k++){if(k)o<<',';o<<'"'<<jesc(x.tags[k])<<'"';}
  o<<"],\"nodes\":"<<s.nodes<<",\"edges\":"<<s.edges
   <<",\"outputs\":"<<s.outputs<<",\"kinds\":"<<s.kinds
   <<",\"warnings\":"<<s.warnings<<",\"errors\":"<<s.errors
   <<",\"valid\":"<<(s.valid?"true":"false")
   <<",\"driven\":\""<<jesc(s.driven)<<"\""
   <<",\"dimmerMean\":"<<s.dimmer_mean<<",\"dimmerMin\":"<<s.dimmer_min
   <<",\"dimmerMax\":"<<s.dimmer_max<<",\"panMean\":"<<s.pan_mean
   <<",\"tiltMean\":"<<s.tilt_mean<<",\"colorMean\":"<<s.color_mean
   <<",\"activeChannels\":"<<s.active_channels
   <<",\"score\":"<<s.score<<",\"grade\":\""<<s.grade<<"\""
   <<",\"summary\":\""<<jesc(s.summary)<<"\""
   <<",\"channelOverflow\":"<<(s.channel_overflow?"true":"false")<<"}";}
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
} // namespace lumen::fxnodedepth

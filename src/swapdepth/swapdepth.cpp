#include "lumen/swapdepth/swapdepth.hpp"
#include "lumen/patch3/clone_swap.hpp"
#include "lumen/patch3/exchange.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::swapdepth {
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
bool kind_ok(std::string_view k){return k=="swap"||k=="exchange"
 ||k=="rotate"||k=="group"||k=="rig";}
bool cue_ok(std::string_view k){return k=="keep"||k=="remap"
 ||k=="clone"||k=="strip"||k=="follow";}
patch3::PatchedFixture fixture_of(const Profile&x,bool dst){
 return patch3::PatchedFixture{dst?x.dst_id:x.src_id,
  x.name+(dst?" B":" A"),"generic","mode",
  dst?x.dst_universe:x.src_universe,dst?x.dst_address:x.src_address,
  dst?x.dst_footprint:x.src_footprint};}
std::string line_of(const Profile&x){std::ostringstream o;
 o<<"profile "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.kind)<<' '<<esc(x.cue)
  <<' '<<x.src_id<<' '<<x.dst_id<<' '<<x.src_universe<<' '<<x.src_address
  <<' '<<x.dst_universe<<' '<<x.dst_address<<' '<<x.src_footprint
  <<' '<<x.dst_footprint<<' '<<x.cue_refs<<' '<<x.preset_refs<<' '<<x.group_refs
  <<' '<<x.fx_refs<<' '<<(x.locked?1:0)<<' '<<(x.favorite?1:0)
  <<' '<<esc(tags_str(x))<<' '<<esc(x.note);return o.str();}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:21u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.kind=unesc(t[i++]);
 if(v1){x.src_id=std::stoi(t[i++]);x.dst_id=std::stoi(t[i++]);
  x.src_universe=std::stoi(t[i++]);x.src_address=std::stoi(t[i++]);
  if(t.size()>8)x.dst_universe=std::stoi(t[8]);
  x.cue="remap";x.dst_address=1;x.src_footprint=24;x.dst_footprint=24;
  return true;}
 x.cue=unesc(t[i++]);x.src_id=std::stoi(t[i++]);x.dst_id=std::stoi(t[i++]);
 x.src_universe=std::stoi(t[i++]);x.src_address=std::stoi(t[i++]);
 x.dst_universe=std::stoi(t[i++]);x.dst_address=std::stoi(t[i++]);
 x.src_footprint=std::stoi(t[i++]);x.dst_footprint=std::stoi(t[i++]);
 x.cue_refs=std::stoi(t[i++]);x.preset_refs=std::stoi(t[i++]);
 x.group_refs=std::stoi(t[i++]);x.fx_refs=std::stoi(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.kind+"|"+x.cue
 +"|"+std::to_string(x.src_id)+"|"+std::to_string(x.dst_id)
 +"|"+std::to_string(x.src_universe)+"|"+std::to_string(x.src_address);}
} // namespace
Stats stats(const Profile&x){
 static std::unordered_map<std::string,Stats> cache;
 std::string key=x.kind+"|"+x.cue+"|"+std::to_string(x.src_id)
  +"|"+std::to_string(x.dst_id)+"|"+std::to_string(x.src_universe)
  +"|"+std::to_string(x.src_address)+"|"+std::to_string(x.dst_universe)
  +"|"+std::to_string(x.dst_address)+"|"+std::to_string(x.src_footprint)
  +"|"+std::to_string(x.dst_footprint)+"|"+std::to_string(x.cue_refs)
  +"|"+std::to_string(x.preset_refs)+"|"+std::to_string(x.group_refs)
  +"|"+std::to_string(x.fx_refs);
 auto hit=cache.find(key);if(hit!=cache.end())return hit->second;
 Stats s;
 s.src_end=x.src_address+x.src_footprint-1;
 s.dst_end=x.dst_address+x.dst_footprint-1;
 s.slot_delta=x.dst_footprint-x.src_footprint;
 s.src_slots=x.src_footprint;s.dst_slots=x.dst_footprint;
 s.total_refs=x.cue_refs+x.preset_refs+x.group_refs+x.fx_refs;
 s.remap_refs=x.cue=="keep"?0:x.cue=="remap"?x.cue_refs+x.preset_refs+x.fx_refs
  :x.cue=="follow"?x.cue_refs+x.group_refs:s.total_refs;
 s.refs_per_cue=s.total_refs/std::max(1,x.cue_refs);
 s.fit_ratio=double(std::min(x.src_footprint,x.dst_footprint))
  /std::max(1,std::max(x.src_footprint,x.dst_footprint));
 int fit_slots=std::max(0,std::min(x.dst_footprint,513-x.dst_address));
 s.fit_frac=x.dst_footprint>0?double(fit_slots)/x.dst_footprint:0;
 int overlap=0;
 if(x.src_universe==x.dst_universe){
  int lo=std::max(x.src_address,x.dst_address);
  int hi=std::min(int(s.src_end),int(s.dst_end));
  overlap=std::max(0,hi-lo+1);}
 s.overlap_frac=double(overlap)/std::max(1,std::max(x.src_footprint,x.dst_footprint));
 s.overflow=s.src_end>512||s.dst_end>512;
 s.conflict=overlap>0&&x.kind!="swap"&&x.kind!="exchange";
 // swap/exchange trade slots: overlap of the two ranges is the point,
 // final-state validity comes from the patch3 preview below.
 s.unmatched=(s.slot_delta!=0)||(x.cue=="strip"&&s.total_refs>0)
  ||(x.cue=="keep"&&s.total_refs>0&&x.kind=="rig");
 auto a=fixture_of(x,false),b=fixture_of(x,true);
 std::vector<patch3::PatchedFixture> both{a,b};
 bool plan_ok=false;int plan_issues=0;
 if(x.kind=="swap"){auto p=patch3::planPermuteAddresses(both,
   {{x.src_id,x.dst_id},{x.dst_id,x.src_id}});
  plan_ok=p.ok;plan_issues=int(p.issues.size());}
 else if(x.kind=="rotate"){auto p=patch3::planRotateAddresses(both,
   {x.src_id,x.dst_id});plan_ok=p.ok;plan_issues=int(p.issues.size());}
 else if(x.kind=="group"){auto p=patch3::planGroupSwap(both,
   {x.src_id},{x.dst_id});plan_ok=p.permutation.ok;
  plan_issues=int(p.issues.size());}
 else if(x.kind=="rig"){auto p=patch3::planRigExchange({a},{b});
  plan_ok=p.ok;plan_issues=int(p.issues.size());}
 else{auto p=patch3::previewExchangeFixtures(both,x.src_id,x.dst_id);
  plan_ok=p.ok;plan_issues=int(p.issues.size());}
 s.valid=plan_ok&&!s.overflow;
 s.warnings=plan_issues;
 if(s.overflow)s.warnings++;
 if(s.conflict)s.warnings++;
 if(s.slot_delta!=0)s.warnings++;
 if(x.cue=="strip"&&s.total_refs>0)s.warnings++;
 if(s.total_refs>5000)s.warnings++;
 s.confidence=std::clamp(1.0-0.15*s.warnings-(1.0-s.fit_ratio)*0.4,0.0,1.0);
 double sc=100;
 if(!s.valid)sc-=45;
 if(s.overflow)sc-=25;
 if(s.conflict)sc-=20;
 if(s.unmatched)sc-=12;
 sc-=(1.0-s.fit_ratio)*20;
 if(x.cue=="strip"&&s.total_refs>0)sc-=15;
 if(s.total_refs>5000)sc-=8;
 sc-=std::min(12,s.warnings*3);
 s.score=int(std::clamp(std::lround(sc),0L,100L));
 s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,s);return s;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!kind_ok(x.kind))return fail(e,"kind sconosciuto (swap/exchange/rotate/group/rig)");
 if(!cue_ok(x.cue))return fail(e,"cue policy sconosciuta (keep/remap/clone/strip/follow)");
 if(x.src_id<1||x.src_id>99999||x.dst_id<1||x.dst_id>99999)
  return fail(e,"fixture id fuori range 1..99999");
 if(x.src_id==x.dst_id)return fail(e,"src e dst fixture devono differire");
 if(x.src_universe<1||x.src_universe>64||x.dst_universe<1||x.dst_universe>64)
  return fail(e,"universo fuori range 1..64");
 if(x.src_address<1||x.src_address>512||x.dst_address<1||x.dst_address>512)
  return fail(e,"indirizzo DMX fuori range 1..512");
 if(x.src_footprint<1||x.src_footprint>512||x.dst_footprint<1||x.dst_footprint>512)
  return fail(e,"footprint fuori range 1..512 slot");
 if(x.cue_refs<0||x.cue_refs>100000||x.preset_refs<0||x.preset_refs>100000
  ||x.group_refs<0||x.group_refs>100000||x.fx_refs<0||x.fx_refs>100000)
  return fail(e,"riferimenti cue/preset/group/fx fuori range 0..100000");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="swap-concert";a.name="Swap spot concerto";
 a.kind="swap";a.cue="remap";a.src_id=1;a.dst_id=2;
 a.src_universe=1;a.src_address=1;a.dst_universe=1;a.dst_address=25;
 a.src_footprint=24;a.dst_footprint=24;a.cue_refs=120;a.preset_refs=40;
 a.group_refs=8;a.fx_refs=30;a.favorite=true;a.tags={"concert","swap"};
 a.note="seed etichettato demo, piano intent non applicato";
 Profile b;b.id="exchange-theatre";b.name="Exchange wash teatro";
 b.kind="exchange";b.cue="follow";b.src_id=11;b.dst_id=12;
 b.src_universe=2;b.src_address=1;b.dst_universe=2;b.dst_address=37;
 b.src_footprint=36;b.dst_footprint=36;b.cue_refs=200;b.preset_refs=60;
 b.group_refs=12;b.fx_refs=45;b.tags={"theatre","exchange"};
 Profile c;c.id="rig-festival";c.name="Rig exchange festival";
 c.kind="rig";c.cue="clone";c.src_id=101;c.dst_id=201;
 c.src_universe=3;c.src_address=1;c.dst_universe=4;c.dst_address=1;
 c.src_footprint=48;c.dst_footprint=40;c.cue_refs=80;c.preset_refs=25;
 c.group_refs=6;c.fx_refs=20;c.tags={"festival","rig"};
 profiles_={a,b,c};
 Profile t=a;t.id="tpl-concert";t.name="Concert swap";templates_.push_back(t);
 t=b;t.id="tpl-theatre";t.name="Theatre exchange";templates_.push_back(t);
 t=c;t.id="tpl-festival";t.name="Festival rig";templates_.push_back(t);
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
  else if(op=="src-id"){int v=std::clamp(q->src_id+num,1,99999);
      ok=v!=q->src_id&&v!=q->dst_id;if(ok)q->src_id=v;}
  else if(op=="dst-id"){int v=std::clamp(q->dst_id+num,1,99999);
      ok=v!=q->dst_id&&v!=q->src_id;if(ok)q->dst_id=v;}
  else if(op=="src-universe"){int v=std::clamp(q->src_universe+num,1,64);
      ok=v!=q->src_universe;q->src_universe=v;}
  else if(op=="src-address"){int v=std::clamp(q->src_address+num,1,512);
      ok=v!=q->src_address;q->src_address=v;}
  else if(op=="dst-universe"){int v=std::clamp(q->dst_universe+num,1,64);
      ok=v!=q->dst_universe;q->dst_universe=v;}
  else if(op=="dst-footprint"){int v=std::clamp(q->dst_footprint+num,1,512);
      ok=v!=q->dst_footprint;q->dst_footprint=v;}
  else if(op=="cue-refs"){int v=std::clamp(q->cue_refs+num,0,100000);
      ok=v!=q->cue_refs;q->cue_refs=v;}
  else if(op=="preset-refs"){int v=std::clamp(q->preset_refs+num,0,100000);
      ok=v!=q->preset_refs;q->preset_refs=v;}
  else if(op=="group-refs"){int v=std::clamp(q->group_refs+num,0,100000);
      ok=v!=q->group_refs;q->group_refs=v;}
  else if(op=="kind"){ok=kind_ok(arg)&&q->kind!=arg;
      if(ok)q->kind=std::string(arg);}
  else if(op=="cue"){ok=cue_ok(arg)&&q->cue!=arg;
      if(ok)q->cue=std::string(arg);}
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
   std::string hay=lower(x.id+" "+x.name+" "+x.kind+" "+x.cue+" "
                         +tags_str(x)+" "+x.note);
   if(hay.find(needle)==std::string::npos)continue;}
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){Stats st;if(sort_idx!=1)st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].src_id;break;case 2:k=st.remap_refs;break;
    case 3:k=st.score;break;case 4:k=st.fit_frac;break;
    case 5:k=st.dst_end;break;default:k=0;}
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
  if(!s.valid)o.push_back(x.id+": preview patch3 non valida (stato finale rifiutato)");
  if(s.overflow)o.push_back(x.id+": footprint oltre slot 512 (overflow universo)");
  if(s.conflict)o.push_back(x.id+": range src/dst sovrapposti nello stesso universo");
  if(s.unmatched)o.push_back(x.id+": footprint/policy cue con riferimenti a rischio");
  if(x.cue=="strip"&&s.total_refs>0)
   o.push_back(x.id+": policy strip perde riferimenti cue/preset/group/fx");
  if(s.total_refs>5000)o.push_back(x.id+": oltre 5000 riferimenti da rimappare (hint)");
  if(s.slot_delta!=0)o.push_back(x.id+": footprint src/dst diversi (delta slot)");
  if(x.cue_refs==0)o.push_back(x.id+": nessun riferimento cue dichiarato");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,kind,cue,src_id,dst_id,src_universe,src_address,dst_universe,dst_address,src_footprint,dst_footprint,src_end,dst_end,slot_delta,remap_refs,total_refs,fitRatio,fitFrac,overlap_frac,confidence,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | kind | cue | src | dst | remap refs | grade |\n|---|---|---|---|---|---|---|\n";
 else o<<"RE-PATCH / FIXTURE SWAP REPORT (registry, intent only, "
         "patch3 preview, cue remapping declared, TX OFF)\n";
 for(auto&x:profiles_){auto s=stats(x);char buf[1024];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%s,%d,%d,%d,%d,%d,%d,%d,%d,%.0f,%.0f,%.0f,%.0f,%.0f,%.3f,%.3f,%.3f,%.3f,%d,%s,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.kind.c_str(),x.cue.c_str(),
   x.src_id,x.dst_id,x.src_universe,x.src_address,x.dst_universe,
   x.dst_address,x.src_footprint,x.dst_footprint,s.src_end,s.dst_end,
   s.slot_delta,s.remap_refs,s.total_refs,s.fit_ratio,s.fit_frac,
   s.overlap_frac,s.confidence,s.score,s.grade.c_str(),
   x.locked?1:0,x.favorite?1:0,tags_str(x).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %s | U%d.%d | U%d.%d | %.0f | %s |\n",
   x.id.c_str(),x.name.c_str(),x.kind.c_str(),x.cue.c_str(),
   x.src_universe,x.src_address,x.dst_universe,x.dst_address,
   s.remap_refs,s.grade.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s kind=%s cue=%s src=#%d U%d.%d+%d dst=#%d U%d.%d+%d srcEnd=%.0f dstEnd=%.0f delta=%.0f remapRefs=%.0f totalRefs=%.0f fit=%.2f fitFrac=%.2f overlap=%.2f confidence=%.2f score=%d%s%s%s\n",
   x.id.c_str(),x.name.c_str(),x.kind.c_str(),x.cue.c_str(),
   x.src_id,x.src_universe,x.src_address,x.src_footprint,
   x.dst_id,x.dst_universe,x.dst_address,x.dst_footprint,
   s.src_end,s.dst_end,s.slot_delta,s.remap_refs,s.total_refs,
   s.fit_ratio,s.fit_frac,s.overlap_frac,s.confidence,s.score,
   s.grade.c_str(),x.locked?" locked":"",s.overflow?" OVERFLOW":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-SWAP-2\n";
 o<<"safety txOff=1 intentOnly=1 previewOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-SWAP-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-SWAP-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-SWAP-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-SWAP-2"))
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
  o<<"\n"<<x.id<<" kind "<<x.kind<<" cue "<<x.cue
   <<" src #"<<x.src_id<<" U"<<x.src_universe<<"."<<x.src_address
   <<" dst #"<<x.dst_id<<" U"<<x.dst_universe<<"."<<x.dst_address
   <<" remapRefs "<<s.remap_refs<<" fit "<<s.fit_ratio
   <<" grade "<<s.grade<<(s.overflow?" overflow":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*kind,*cue;int src,dst,uni,addr,fp,cues;};
 static const Base bases[]={
  {"concert","swap","remap",1,2,1,1,24,120},
  {"theatre","exchange","follow",11,12,2,1,36,200},
  {"club","rotate","remap",21,22,3,1,18,60},
  {"broadcast","group","clone",31,32,4,1,30,150},
  {"corporate","swap","keep",41,42,5,1,12,20},
  {"worship","exchange","remap",51,52,6,1,24,90},
  {"festival","rig","clone",101,201,7,1,48,80},
  {"custom","swap","remap",1,2,1,1,24,50}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" swap";x.kind=bs->kind;
  x.cue=bs->cue;
  x.src_id=bs->src+variant*1000;x.dst_id=bs->dst+variant*1000;
  x.src_universe=bs->uni;x.dst_universe=bs->uni;
  x.src_address=bs->addr;
  x.dst_address=std::clamp(bs->addr+bs->fp,1,512);
  x.src_footprint=bs->fp;x.dst_footprint=bs->fp;
  x.cue_refs=std::clamp(bs->cues+energy,0,100000);
  x.preset_refs=bs->cues/3;x.group_refs=8;x.fx_refs=bs->cues/4;
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.note="proposta AI deterministica, piano intent da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&t:x.tags)if(std::find(q.tags.begin(),q.tags.end(),t)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(!s.valid)score-=40;
  if(s.overflow)score-=15;
  if(s.conflict)score-=10;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "kind/cue scopo + tag preferiti + fit footprint/riferimenti"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.overflow?" overflow":"")
  <<" kind "<<p.profile.kind<<" cue "<<p.profile.cue
  <<" src #"<<p.profile.src_id<<" U"<<p.profile.src_universe<<"."<<p.profile.src_address
  <<" dst #"<<p.profile.dst_id<<" U"<<p.profile.dst_universe<<"."<<p.profile.dst_address
  <<" remapRefs "<<s.remap_refs<<" totalRefs "<<s.total_refs
  <<" fit "<<s.fit_ratio<<" grade "<<s.grade<<" score "<<p.score
  <<" previewOnly=1 txOff=1";return o.str();}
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
  <<" envelope=universi 1..64, indirizzi 1..512, footprint 1..512, "
    "preview patch3, intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(!s.valid)return fail(e,"preview patch3 non valida: intent rifiutato");
 if(s.overflow||s.conflict)
  return fail(e,"overflow/conflitto slot: intent rifiutato");
 staged_=std::string(id);log("stage-intent");return true;}
bool Registry::request_output(bool on,std::string*e)const{
 if(on)return fail(e,"output bloccato: demo mode, TX OFF (interlock)");
 return true;}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{
 auto rows=search(text,sort_idx,desc,tag,fav,locked);
 std::string o;o.reserve(256+rows.size()*420);
 char buf[1024];
 std::snprintf(buf,sizeof buf,
  "{\"txOff\":true,\"previewOnly\":true,\"count\":%zu,\"shown\":%zu,"
  "\"staged\":\"%s\",\"profiles\":[",
  profiles_.size(),rows.size(),jesc(staged_).c_str());
 o+=buf;
 for(size_t i=0;i<rows.size();i++){auto&x=rows[i];auto s=stats(x);
  if(i)o+=',';
  std::snprintf(buf,sizeof buf,
   "{\"id\":\"%s\",\"name\":\"%s\",\"kind\":\"%s\","
   "\"cue\":\"%s\",\"srcId\":%d,\"dstId\":%d,\"srcUniverse\":%d,"
   "\"srcAddress\":%d,\"dstUniverse\":%d,\"dstAddress\":%d,\"srcFootprint\":%d,"
   "\"dstFootprint\":%d,\"cueRefs\":%d,\"presetRefs\":%d,\"groupRefs\":%d,"
   "\"fxRefs\":%d,\"locked\":%s,\"favorite\":%s,\"note\":\"%s\",\"tags\":[",
   jesc(x.id).c_str(),jesc(x.name).c_str(),jesc(x.kind).c_str(),jesc(x.cue).c_str(),x.src_id,x.dst_id,
   x.src_universe,x.src_address,x.dst_universe,x.dst_address,x.src_footprint,
   x.dst_footprint,x.cue_refs,x.preset_refs,x.group_refs,x.fx_refs,
   x.locked?"true":"false",x.favorite?"true":"false",jesc(x.note).c_str());
  o+=buf;
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';o+='"';o+=jesc(x.tags[k]);o+='"';}
  std::snprintf(buf,sizeof buf,
   "],\"valid\":%s,\"srcEnd\":%.3f,\"dstEnd\":%.3f,\"slotDelta\":%.3f,"
   "\"remapRefs\":%.2f,\"totalRefs\":%.2f,\"fitRatio\":%.4f,\"srcSlots\":%.1f,"
   "\"fitFrac\":%.4f,\"dstSlots\":%.1f,\"refsPerCue\":%.2f,\"score\":%d,"
   "\"grade\":\"%s\",\"overflow\":%s,\"conflict\":%s,\"unmatched\":%s}",
   s.valid?"true":"false",s.src_end,s.dst_end,s.slot_delta,
   s.remap_refs,s.total_refs,s.fit_ratio,s.src_slots,s.fit_frac,
   s.dst_slots,s.refs_per_cue,s.score,s.grade.c_str(),
   s.overflow?"true":"false",s.conflict?"true":"false",
   s.unmatched?"true":"false");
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
} // namespace lumen::swapdepth

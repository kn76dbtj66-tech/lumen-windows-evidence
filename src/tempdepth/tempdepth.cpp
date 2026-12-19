#include "lumen/tempdepth/tempdepth.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::tempdepth {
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
bool arch_ok(std::string_view k){return k=="tcn"||k=="gru"
 ||k=="transformer"||k=="mlp";}
bool conditioning_ok(std::string_view k){return k=="film"||k=="concat"
 ||k=="embedding"||k=="none";}
const int kHist[]={4,8,12,16,24,32,48,64};
bool history_ok(int r){for(int v:kHist)if(v==r)return true;return false;}
int snap_history(int r,int steps){int i=5;for(int k=0;k<8;k++)if(kHist[k]==r)i=k;
 return kHist[std::clamp(i+steps,0,7)];}
std::string line_of(const Profile&x){std::ostringstream o;
 o<<"profile "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.arch)<<' '<<esc(x.conditioning)
  <<' '<<x.channels<<' '<<x.history_bars<<' '<<x.features_per_bar<<' '<<x.layers
  <<' '<<x.kernel<<' '<<x.dilation_max<<' '<<x.horizon_bars
  <<' '<<x.aux_heads<<' '<<x.dropout_pct<<' '<<x.cpu_pct
  <<' '<<x.confidence_pct<<' '<<x.causal_flag<<' '<<x.context_present
  <<' '<<x.unknown_token_flag<<' '<<x.output_enabled
  <<' '<<(x.locked?1:0)<<' '<<(x.favorite?1:0)
  <<' '<<esc(tags_str(x))<<' '<<esc(x.note);return o.str();}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:23u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.arch=unesc(t[i++]);
 if(v1){x.channels=std::stoi(t[i++]);x.history_bars=std::stoi(t[i++]);
  x.features_per_bar=std::stoi(t[i++]);x.layers=std::stoi(t[i++]);return true;}
 x.conditioning=unesc(t[i++]);x.channels=std::stoi(t[i++]);
 x.history_bars=std::stoi(t[i++]);x.features_per_bar=std::stoi(t[i++]);
 x.layers=std::stoi(t[i++]);x.kernel=std::stoi(t[i++]);
 x.dilation_max=std::stoi(t[i++]);x.horizon_bars=std::stoi(t[i++]);
 x.aux_heads=std::stoi(t[i++]);x.dropout_pct=std::stoi(t[i++]);
 x.cpu_pct=std::stoi(t[i++]);x.confidence_pct=std::stoi(t[i++]);
 x.causal_flag=std::stoi(t[i++]);x.context_present=std::stoi(t[i++]);
 x.unknown_token_flag=std::stoi(t[i++]);x.output_enabled=std::stoi(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.arch+"|"+x.conditioning
 +"|"+std::to_string(x.channels)+"|"+std::to_string(x.history_bars)
 +"|"+std::to_string(x.features_per_bar)+"|"+std::to_string(x.layers)
 +"|"+std::to_string(x.unknown_token_flag);}
} // namespace
Stats stats(const Profile&x){
 static std::unordered_map<std::string,Stats> cache;
 std::string key=x.arch+"|"+x.conditioning+"|"+std::to_string(x.channels)
  +"|"+std::to_string(x.history_bars)+"|"+std::to_string(x.features_per_bar)
  +"|"+std::to_string(x.layers)+"|"+std::to_string(x.kernel)
  +"|"+std::to_string(x.dilation_max)+"|"+std::to_string(x.horizon_bars)
  +"|"+std::to_string(x.aux_heads)+"|"+std::to_string(x.dropout_pct)
  +"|"+std::to_string(x.cpu_pct)+"|"+std::to_string(x.confidence_pct)
  +"|"+std::to_string(x.causal_flag)+"|"+std::to_string(x.context_present)
  +"|"+std::to_string(x.unknown_token_flag)+"|"+std::to_string(x.output_enabled);
 auto hit=cache.find(key);if(hit!=cache.end())return hit->second;
 Stats s;
 // Deterministic sequence-context model over the declared profile
 // only: no weights loaded, no inference, no live state read.
 // Receptive field: dilated causal TCN 1+(kernel-1)*sum(dilations)
 // with dilations 1,2,4,... capped at dilation_max; recurrent/
 // attention archs see the whole declared history; mlp sees 1 bar
 // (flattened history, no temporal inductive bias).
 bool has_context=x.context_present!=0;
 s.awaiting_context=!has_context;
 s.noncausal_blocked=(x.causal_flag==0);
 long dil_sum=0;for(int i=0;i<std::clamp(x.layers,0,8);i++)
  dil_sum+=std::min(1<<i,std::max(1,x.dilation_max));
 if(x.arch=="tcn")s.receptive_field=int(1+std::max(0,x.kernel-1)*dil_sum);
 else if(x.arch=="mlp")s.receptive_field=1;
 else s.receptive_field=std::max(0,x.history_bars);
 s.effective_history=std::min(std::max(0,x.history_bars),s.receptive_field);
 if(x.arch=="mlp")s.effective_history=std::max(0,x.history_bars);
 s.effective_channels=x.channels;
 s.active=x.conditioning;
 // fallback = declared history shorter than receptive field:
 // context is truncated/padded, coverage below 100% (declared).
 s.fallback=x.arch=="tcn"&&x.history_bars<s.receptive_field;
 s.coverage_pct=s.receptive_field>0?int(std::clamp(std::lround(
   100.0*std::min(x.history_bars,s.receptive_field)/s.receptive_field),0L,100L)):0;
 if(x.arch=="mlp")s.coverage_pct=100;
 // Parameter estimate (thousands): input projection + per-layer
 // temporal weights + FiLM/embedding conditioning + aux heads.
 double c=std::max(0,x.channels),f=std::max(0,x.features_per_bar);
 double params=f*c;
 if(x.arch=="tcn")params+=x.layers*(double(x.kernel)*c*c+2*c);
 else if(x.arch=="gru")params+=x.layers*3*c*(c+f+1);
 else if(x.arch=="transformer")params+=x.layers*12*c*c;
 else params+=double(x.history_bars)*f*c;
 if(x.conditioning=="film")params+=x.layers*2*c*8;
 else if(x.conditioning=="embedding")params+=13*c;
 params+=x.aux_heads*c*16+9*c;
 s.params_k=int(std::lround(params/1000.0));
 // MAC estimate per sequence (thousands) + latency model at the
 // simulated cpu load; memory = fp32 weights estimate (KB).
 double macs=params*std::max(1,x.history_bars);
 if(x.arch=="mlp")macs=params;
 s.macs_k=int(std::lround(macs/1000.0));
 s.latency_us=int(std::lround(s.macs_k*1.0*(100+x.cpu_pct)/100.0));
 s.memory_kb=s.params_k*4;
 s.cpu_out_pct=std::clamp(x.cpu_pct+(x.channels>128?10:x.channels>64?5:0)
   +(s.latency_us>10000?10:0),0,100);
 s.context_ok=has_context&&!s.noncausal_blocked&&x.history_bars>=4;
 s.safety_ok=s.context_ok&&x.output_enabled==0
   &&x.confidence_pct>=50&&s.latency_us<=10000;
 s.state=s.noncausal_blocked?"noncausal-blocked"
   :s.awaiting_context?"awaiting-context"
   :s.fallback?"truncated-context":"ready";
 s.code=s.awaiting_context?"no-context"
   :s.noncausal_blocked?"noncausal"
   :s.fallback?"context-truncated":"model-only";
 s.warnings=0;
 if(s.fallback)s.warnings++;
 if(x.history_bars<8)s.warnings++;
 if(s.latency_us>10000)s.warnings++;
 if(s.coverage_pct<50)s.warnings++;
 if(x.cpu_pct>85)s.warnings++;
 if(x.aux_heads==0)s.warnings++;
 if(x.dropout_pct>50)s.warnings++;
 if(x.unknown_token_flag==0&&(x.conditioning=="film"
    ||x.conditioning=="embedding"))s.warnings++;
 if(x.conditioning=="none")s.warnings++;
 s.valid=s.context_ok;
 double sc=100;
 if(s.noncausal_blocked)sc-=55;
 if(s.awaiting_context)sc-=45;
 if(s.fallback)sc-=10;
 if(s.coverage_pct<50)sc-=10;else if(s.coverage_pct<80)sc-=5;
 if(s.latency_us>10000)sc-=15;else if(s.latency_us>5000)sc-=5;
 if(x.confidence_pct<50)sc-=12;
 if(x.cpu_pct>85)sc-=10;else if(x.cpu_pct>70)sc-=5;
 if(x.aux_heads==0)sc-=4;
 if(!s.safety_ok)sc-=20;
 sc-=std::min(15,s.warnings*3);
 s.score=int(std::clamp(std::lround(sc),0L,100L));
 s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,s);return s;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!arch_ok(x.arch))return fail(e,"arch sconosciuta (tcn/gru/transformer/mlp)");
 if(!conditioning_ok(x.conditioning))
  return fail(e,"conditioning sconosciuto (film/concat/embedding/none)");
 if(x.channels<8||x.channels>256)return fail(e,"canali modello fuori range 8..256");
 if(!history_ok(x.history_bars))
  return fail(e,"history fuori set dichiarato (4,8,12,16,24,32,48,64 barre)");
 if(x.features_per_bar<4||x.features_per_bar>64)
  return fail(e,"features/bar fuori range 4..64");
 if(x.layers<1||x.layers>8)return fail(e,"layer fuori range 1..8");
 if(x.kernel<2||x.kernel>7)return fail(e,"kernel fuori range 2..7");
 if(x.dilation_max<1||x.dilation_max>64
    ||(x.dilation_max&(x.dilation_max-1))!=0)
  return fail(e,"dilation max fuori range 1..64 o non potenza di due");
 if(x.horizon_bars<1||x.horizon_bars>16)return fail(e,"horizon fuori range 1..16 barre");
 if(x.aux_heads<0||x.aux_heads>8)return fail(e,"aux heads fuori range 0..8");
 if(x.dropout_pct<0||x.dropout_pct>80)return fail(e,"dropout fuori range 0..80");
 if(x.cpu_pct<0||x.cpu_pct>100)return fail(e,"cpu simulata fuori range 0..100");
 if(x.confidence_pct<0||x.confidence_pct>100)
  return fail(e,"confidence floor simulata fuori range 0..100");
 if((x.causal_flag!=0&&x.causal_flag!=1)
    ||(x.context_present!=0&&x.context_present!=1)
    ||(x.unknown_token_flag!=0&&x.unknown_token_flag!=1))
  return fail(e,"flag causal/context/unknown-token devono essere 0|1");
 if(x.conditioning=="film"&&x.arch!="tcn"&&x.arch!="transformer")
  return fail(e,"film: solo tcn/transformer nel modello registry");
 if(x.arch=="mlp"&&x.conditioning!="none"&&x.conditioning!="concat")
  return fail(e,"mlp: conditioning solo none/concat nel modello registry");
 if(x.unknown_token_flag==1&&x.conditioning!="film"
    &&x.conditioning!="embedding")
  return fail(e,"unknown token: solo film/embedding nel modello registry");
 if(x.output_enabled!=0)
  return fail(e,"output_enabled deve restare 0 (TX OFF interlock)");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="tmp-tcn-concert";a.name="Concerto TCN v2";
 a.arch="tcn";a.conditioning="film";a.channels=64;a.history_bars=32;
 a.features_per_bar=16;a.layers=4;a.kernel=3;a.dilation_max=8;
 a.horizon_bars=4;a.aux_heads=3;a.dropout_pct=10;
 a.cpu_pct=45;a.confidence_pct=70;
 a.favorite=true;a.tags={"concert","tcn"};
 a.note="seed etichettato demo, contesto simulato model only";
 Profile b;b.id="tmp-gru-theatre";b.name="Teatro GRU";
 b.arch="gru";b.conditioning="embedding";b.channels=48;b.history_bars=24;
 b.features_per_bar=16;b.layers=2;b.kernel=3;b.dilation_max=4;
 b.horizon_bars=4;b.aux_heads=2;b.dropout_pct=15;
 b.cpu_pct=30;b.confidence_pct=65;
 b.tags={"theatre","gru"};
 Profile c;c.id="tmp-mlp-club";c.name="Club MLP baseline";
 c.arch="mlp";c.conditioning="concat";c.channels=128;c.history_bars=8;
 c.features_per_bar=12;c.layers=2;c.kernel=3;c.dilation_max=1;
 c.horizon_bars=2;c.aux_heads=0;c.dropout_pct=20;
 c.unknown_token_flag=0;c.cpu_pct=65;c.confidence_pct=55;
 c.tags={"club","mlp"};
 profiles_={a,b,c};
 Profile tt=a;tt.id="tpl-concert";tt.name="Concert temporal";templates_.push_back(tt);
 tt=b;tt.id="tpl-theatre";tt.name="Theatre temporal";templates_.push_back(tt);
 tt=c;tt.id="tpl-club";tt.name="Club temporal";templates_.push_back(tt);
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
  else if(op=="channels")delta(q->channels,8,256);
  else if(op=="history"){int v=snap_history(q->history_bars,num);
      ok=v!=q->history_bars;q->history_bars=v;}
  else if(op=="features")delta(q->features_per_bar,4,64);
  else if(op=="layers")delta(q->layers,1,8);
  else if(op=="kernel")delta(q->kernel,2,7);
  else if(op=="dilation"){int v=q->dilation_max;for(int k=0;k<num;k++)v*=2;for(int k=0;k<-num;k++)v/=2;v=std::clamp(v,1,64);ok=v!=q->dilation_max;q->dilation_max=v;}
  else if(op=="horizon")delta(q->horizon_bars,1,16);
  else if(op=="auxheads")delta(q->aux_heads,0,8);
  else if(op=="dropout")delta(q->dropout_pct,0,80);
  else if(op=="cpu")delta(q->cpu_pct,0,100);
  else if(op=="confidence")delta(q->confidence_pct,0,100);
  else if(op=="arch"){Profile cand=*q;cand.arch=std::string(arg);
      ok=arch_ok(arg)&&q->arch!=arg&&validate(cand);
      if(ok)q->arch=std::string(arg);}
  else if(op=="conditioning"){Profile cand=*q;cand.conditioning=std::string(arg);
      ok=conditioning_ok(arg)&&q->conditioning!=arg&&validate(cand);
      if(ok)q->conditioning=std::string(arg);}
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
   std::string hay=lower(x.id+" "+x.name+" "+x.arch+" "+x.conditioning+" "
                         +tags_str(x)+" "+x.note);
   if(hay.find(needle)==std::string::npos)continue;}
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].channels;break;case 2:k=st.receptive_field;break;
    case 3:k=st.score;break;case 4:k=o[i].history_bars;break;
    case 5:k=st.latency_us;break;default:k=0;}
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
  if(s.noncausal_blocked)o.push_back(x.id+": masking non causale dichiarato (intent bloccato)");
  if(s.awaiting_context)o.push_back(x.id+": nessun contesto sequenza simulato (awaiting-context)");
  if(s.fallback)o.push_back(x.id+": history < receptive field (contesto troncato/padding)");
  if(x.history_bars<8)o.push_back(x.id+": history <8 barre (contesto corto)");
  if(s.latency_us>10000)o.push_back(x.id+": latenza inferenza stimata >10ms");
  if(s.coverage_pct<50)o.push_back(x.id+": coverage contesto <50%");
  if(x.cpu_pct>85)o.push_back(x.id+": cpu simulata >85%");
  if(x.aux_heads==0)o.push_back(x.id+": nessuna aux head (next-section/horizon)");
  if(x.confidence_pct<50)o.push_back(x.id+": confidence floor <50% (stage bloccato)");
  if(!s.safety_ok)o.push_back(x.id+": safety gate temporale non verificato");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");
  if(!combos.insert(x.arch+"/"+x.conditioning+"/"+std::to_string(x.channels)).second)
   o.push_back(x.id+": combo arch/conditioning/canali duplicata nel registry");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,arch,conditioning,channels,history_bars,features_per_bar,layers,kernel,dilation_max,state,active,receptive_field,fallback,awaiting_context,context_ok,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | arch | channels | state | grade |\n|---|---|---|---|---|---|\n";
 else o<<"TEMPDEPTH REPORT (registry, intent only, simulated context, "
         "model only, TX OFF)\n";
 for(auto&x:profiles_){auto s=stats(x);char buf[1024];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%s,%d,%d,%d,%d,%d,%d,%s,%s,%d,%d,%d,%d,%d,%s,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.arch.c_str(),x.conditioning.c_str(),
   x.channels,x.history_bars,x.features_per_bar,x.layers,x.kernel,
   x.dilation_max,s.state.c_str(),s.active.c_str(),
   s.receptive_field,s.fallback?1:0,s.awaiting_context?1:0,
   s.context_ok?1:0,s.score,s.grade.c_str(),
   x.locked?1:0,x.favorite?1:0,tags_str(x).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %d | %s | %s |\n",
   x.id.c_str(),x.name.c_str(),x.arch.c_str(),x.channels,
   s.state.c_str(),s.grade.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s arch=%s conditioning=%s ch%d history=%d features=%d layers=%d kernel=%d dilation=%d state=%s active=%s receptive_field=%d fallback=%d awaitingContext=%d contextOk=%d score=%d%s%s%s\n",
   x.id.c_str(),x.name.c_str(),x.arch.c_str(),x.conditioning.c_str(),
   x.channels,x.history_bars,x.features_per_bar,x.layers,x.kernel,
   x.dilation_max,s.state.c_str(),s.active.c_str(),
   s.receptive_field,s.fallback?1:0,s.awaiting_context?1:0,
   s.context_ok?1:0,s.score,s.grade.c_str(),
   x.locked?" locked":"",s.noncausal_blocked?" NONCAUSAL-BLOCKED":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-TEMPDEPTH-2\n";
 o<<"safety txOff=1 intentOnly=1 modelOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-TEMPDEPTH-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-TEMPDEPTH-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-TEMPDEPTH-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-TEMPDEPTH-2"))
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
  <<" modelOnly=1 txOff=1";
 for(auto&x:profiles_){auto s=stats(x);
  o<<"\n"<<x.id<<" arch "<<x.arch<<" ch"<<x.channels
   <<" state "<<s.state<<" conditioning "<<s.active
   <<" receptive_field "<<s.receptive_field<<" fallback "<<(s.fallback?1:0)
   <<" grade "<<s.grade<<(s.noncausal_blocked?" noncausal_blocked":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*arch,*conditioning;int channels,history,features,layers;};
 static const Base bases[]={
  {"concert","tcn","film",64,32,16,4},
  {"theatre","gru","embedding",48,24,16,2},
  {"club","tcn","film",64,16,16,4},
  {"broadcast","transformer","film",96,32,16,4},
  {"corporate","mlp","concat",64,8,12,2},
  {"worship","gru","embedding",48,24,16,2},
  {"festival","tcn","film",96,48,20,5},
  {"custom","tcn","film",64,32,16,4}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" temporal";x.arch=bs->arch;
  x.conditioning=bs->conditioning;x.channels=bs->channels;
  x.history_bars=bs->history;
  x.features_per_bar=std::clamp(bs->features+(variant%3)*4,4,64);
  x.layers=bs->layers;
  x.cpu_pct=std::clamp(25+energy/2,0,100);
  x.confidence_pct=std::clamp(50+energy/3,0,100);
  if(x.conditioning!="film"&&x.conditioning!="embedding")x.unknown_token_flag=0;
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.note="proposta AI deterministica, contesto simulato da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&tg:x.tags)if(std::find(q.tags.begin(),q.tags.end(),tg)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(s.noncausal_blocked)score-=40;
  if(s.awaiting_context)score-=40;
  if(s.fallback)score-=15;
  if(!s.safety_ok)score-=30;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "arch/conditioning scopo + tag preferiti + fit coverage/latenza stimata"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.noncausal_blocked?" noncausal_blocked":"")
  <<" arch "<<p.profile.arch<<" ch"<<p.profile.channels
  <<" state "<<s.state<<" conditioning "<<s.active
  <<" receptive_field "<<s.receptive_field<<" fallback "<<(s.fallback?1:0)
  <<" context_ok "<<(s.context_ok?1:0)
  <<" grade "<<s.grade<<" score "<<p.score
  <<" modelOnly=1 txOff=1";return o.str();}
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
  <<" envelope=canali 8..256, history set dichiarato, features 4..64, "
    "receptive field causale e coverage su profilo dichiarato, "
    "model only (nessun peso caricato, contesto simulato), "
    "intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(s.noncausal_blocked)return fail(e,"masking non causale: intent temporale rifiutato");
 if(s.awaiting_context)return fail(e,"nessun contesto simulato: intent rifiutato");
 if(s.latency_us>10000)return fail(e,"latenza stimata >10ms: intent rifiutato, correggi profilo");
 if(q->confidence_pct<50)return fail(e,"confidence floor <50%: intent rifiutato");
 if(!s.safety_ok)return fail(e,"safety gate temporale non verificato: intent rifiutato");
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
  "{\"txOff\":true,\"modelOnly\":true,\"count\":%zu,\"shown\":%zu,"
  "\"staged\":\"%s\",\"profiles\":[",
  profiles_.size(),rows.size(),jesc(staged_).c_str());
 o+=buf;
 for(size_t i=0;i<rows.size();i++){auto&x=rows[i];auto s=stats(x);
  if(i)o+=',';
  std::snprintf(buf,sizeof buf,
   "{\"id\":\"%s\",\"name\":\"%s\",\"kind\":\"%s\",\"arch\":\"%s\","
   "\"conditioning\":\"%s\",\"channels\":%d,\"historyBars\":%d,\"featuresPerBar\":%d,"
   "\"layers\":%d,\"kernel\":%d,\"dilationMax\":%d,"
   "\"horizonBars\":%d,\"auxHeads\":%d,\"dropoutPct\":%d,\"cpuPct\":%d,\"confidencePct\":%d,"
   "\"causalFlag\":%d,\"contextPresent\":%d,\"unknownTokenFlag\":%d,\"outputEnabled\":%d,"
   "\"locked\":%s,\"favorite\":%s,\"note\":\"%s\",\"tags\":[",
   jesc(x.id).c_str(),jesc(x.name).c_str(),jesc(x.arch).c_str(),
   jesc(x.arch).c_str(),jesc(x.conditioning).c_str(),x.channels,x.history_bars,
   x.features_per_bar,x.layers,x.kernel,x.dilation_max,
   x.horizon_bars,x.aux_heads,x.dropout_pct,x.cpu_pct,
   x.confidence_pct,x.causal_flag,x.context_present,x.unknown_token_flag,
   x.output_enabled,
   x.locked?"true":"false",x.favorite?"true":"false",jesc(x.note).c_str());
  o+=buf;
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';o+='"';o+=jesc(x.tags[k]);o+='"';}
  std::snprintf(buf,sizeof buf,
   "],\"valid\":%s,\"state\":\"%s\",\"active\":\"%s\",\"code\":\"%s\","
   "\"receptiveField\":%d,\"fallback\":%s,\"awaitingContext\":%s,"
   "\"noncausalBlocked\":%s,\"contextOk\":%s,\"safetyOk\":%s,\"paramsK\":%d,\"coveragePct\":%d,\"cpuOutPct\":%d,\"latencyUs\":%d,\"macs_k\":%d,\"effectiveHistory\":%d,\"effectiveChannels\":%d,\"memoryKb\":%d,"
   "\"warnings\":%d,\"score\":%d,\"grade\":\"%s\"}",
   s.valid?"true":"false",jesc(s.state).c_str(),jesc(s.active).c_str(),
   jesc(s.code).c_str(),s.receptive_field,s.fallback?"true":"false",
   s.awaiting_context?"true":"false",
   s.noncausal_blocked?"true":"false",s.context_ok?"true":"false",
   s.safety_ok?"true":"false",
   s.params_k,s.coverage_pct,s.cpu_out_pct,s.latency_us,s.macs_k,
   s.effective_history,s.effective_channels,s.memory_kb,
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
} // namespace lumen::tempdepth

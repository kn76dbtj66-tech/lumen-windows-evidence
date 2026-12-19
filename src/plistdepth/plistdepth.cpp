#include "lumen/plistdepth/plistdepth.hpp"
#include "lumen/media2/content.hpp"
#include "lumen/media3/library.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::plistdepth {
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
bool mode_ok(std::string_view k){return k=="sequential"||k=="loop"
 ||k=="shuffle"||k=="audit";}
bool proxy_ok(std::string_view k){return k=="proxy-ready"||k=="locked-down"
 ||k=="original-only"||k=="preview-only";}
const int kDurationBudget[]={60,120,300,600,900,1800,3600,7200};
bool duration_budget_ok(int r){for(int v:kDurationBudget)if(v==r)return true;return false;}
int snap_duration_budget(int r,int steps){int i=3;for(int k=0;k<8;k++)if(kDurationBudget[k]==r)i=k;
 return kDurationBudget[std::clamp(i+steps,0,7)];}
std::string line_of(const Profile&x){std::ostringstream o;
 o<<"profile "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.mode)<<' '<<esc(x.proxy_policy)
  <<' '<<x.clip_cap<<' '<<x.duration_budget_s<<' '<<x.crossfade_ms<<' '<<x.preload_clips
  <<' '<<x.missing_cap<<' '<<x.layer_cap<<' '<<x.title_cap
  <<' '<<x.codec_count<<' '<<x.cpu_load_pct<<' '<<x.complexity_pct
  <<' '<<x.confidence_pct<<' '<<x.rights_flag<<' '<<x.decoder_present
  <<' '<<x.gapless_flag<<' '<<x.output_enabled
  <<' '<<(x.locked?1:0)<<' '<<(x.favorite?1:0)
  <<' '<<esc(tags_str(x))<<' '<<esc(x.note)<<' '<<esc(x.clips);return o.str();}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:23u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.mode=unesc(t[i++]);
 if(v1){x.clip_cap=std::stoi(t[i++]);x.duration_budget_s=std::stoi(t[i++]);
  x.crossfade_ms=std::stoi(t[i++]);x.preload_clips=std::stoi(t[i++]);return true;}
 x.proxy_policy=unesc(t[i++]);x.clip_cap=std::stoi(t[i++]);
 x.duration_budget_s=std::stoi(t[i++]);x.crossfade_ms=std::stoi(t[i++]);
 x.preload_clips=std::stoi(t[i++]);x.missing_cap=std::stoi(t[i++]);
 x.layer_cap=std::stoi(t[i++]);x.title_cap=std::stoi(t[i++]);
 x.codec_count=std::stoi(t[i++]);x.cpu_load_pct=std::stoi(t[i++]);
 x.complexity_pct=std::stoi(t[i++]);x.confidence_pct=std::stoi(t[i++]);
 x.rights_flag=std::stoi(t[i++]);x.decoder_present=std::stoi(t[i++]);
 x.gapless_flag=std::stoi(t[i++]);x.output_enabled=std::stoi(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);if(i<t.size())x.clips=unesc(t[i++]);return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.mode+"|"+x.proxy_policy
 +"|"+std::to_string(x.clip_cap)+"|"+std::to_string(x.duration_budget_s)
 +"|"+std::to_string(x.crossfade_ms)+"|"+std::to_string(x.preload_clips)
 +"|"+std::to_string(x.gapless_flag)+"|"+x.clips;}
} // namespace
Stats stats(const Profile&x){
 struct Derived{int clip_count=0,total=0,eff=0,healthy=0,missing=0,hits=0,codecs=0,dup=0,rating=0,parse_errors=0,max_title=0,order_ok=1,lib_total=0;};
 static std::unordered_map<std::string,Derived> dcache;
 std::string dkey=x.mode+"|"+x.proxy_policy+"|"+std::to_string(x.crossfade_ms)+"|"+x.clips;
 auto dhit=dcache.find(dkey);
 if(dhit!=dcache.end()){
  const Derived&d=dhit->second;Stats s;s.active=x.proxy_policy;
  s.awaiting_decoder=x.decoder_present==0;s.clips_bytes=int(x.clips.size());
  s.clip_count=d.clip_count;s.total_duration_s=d.total;s.effective_duration_s=d.eff;
  s.healthy_count=d.healthy;s.missing_count=d.missing;s.search_hits=d.hits;
  s.unique_codecs=d.codecs;s.duplicate_count=d.dup;s.rating_mean_x10=d.rating;
  int parse_errors=d.parse_errors,max_title=d.max_title;
  bool caps_ok=s.clip_count<=x.clip_cap&&s.missing_count<=x.missing_cap
   &&max_title<=x.title_cap&&(x.codec_count==0||s.unique_codecs<=x.codec_count)
   &&s.effective_duration_s<=x.duration_budget_s&&parse_errors==0;
  s.budget_pct=x.duration_budget_s>0?int(std::clamp(std::lround(100.0*s.effective_duration_s/x.duration_budget_s),0L,100L)):100;
  s.rights_blocked=s.clip_count>0&&x.rights_flag==0;
  s.degraded=parse_errors>0||!caps_ok||s.budget_pct>80||x.cpu_load_pct>65||x.clips.empty()||s.clip_count==0||!d.order_ok||d.lib_total!=s.clip_count;
  s.seek_latency_us=int(std::lround((200.0+s.clip_count*40.0+s.total_duration_s*2.0+x.preload_clips*100.0)*(100+std::clamp(x.cpu_load_pct,0,100)+std::clamp(x.complexity_pct,0,100))/100.0));
  s.load_pct=std::clamp(x.cpu_load_pct+s.budget_pct/4+(s.seek_latency_us>10000?10:0),0,100);
  s.valid=s.playlist_ok=parse_errors==0&&s.clip_count>0&&!s.awaiting_decoder&&!s.rights_blocked&&caps_ok;
  s.safety_ok=s.playlist_ok&&x.output_enabled==0&&x.rights_flag!=0&&x.codec_count>=1&&x.confidence_pct>=50&&s.seek_latency_us<=10000&&x.mode!="audit"&&x.proxy_policy!="locked-down"&&s.missing_count==0;
  s.state=s.rights_blocked?"rights-blocked":s.awaiting_decoder?"awaiting-decoder":parse_errors>0?"parse-error":s.degraded?"degraded":"ready";
  s.code=s.awaiting_decoder?"no-decoder":s.rights_blocked?"no-rights":parse_errors>0?"parse-error":s.degraded?"caps-exceeded":"metadata-only";
  s.warnings=parse_errors+(s.degraded?1:0)+(s.budget_pct>80)+(s.seek_latency_us>10000)+(x.complexity_pct>85)+(x.codec_count==0)+(x.cpu_load_pct>65)+(x.gapless_flag==0)+(x.proxy_policy=="locked-down")+(s.missing_count>0)+(s.duplicate_count>0)+(s.clip_count==0);
  double sc=100-(s.rights_blocked?55:0)-(s.awaiting_decoder?45:0)-(parse_errors>0?40:0)-(s.degraded?10:0)-(s.budget_pct>80?10:s.budget_pct>50?5:0)-(s.seek_latency_us>10000?15:s.seek_latency_us>5000?5:0)-(x.confidence_pct<50?12:0)-(x.complexity_pct>85?10:x.complexity_pct>70?5:0)-(x.codec_count==0?4:0)-(!s.safety_ok?20:0)-std::min(15,s.warnings*3);
  s.score=int(std::clamp(std::lround(sc),0L,100L));
  s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
  return s;}
 Stats s;s.active=x.proxy_policy;
 // Real media2/media3 derivation from declared clips (metadata
 // only: nothing opened/decoded, no playback, TX OFF).
 s.awaiting_decoder=x.decoder_present==0;
 s.clips_bytes=int(x.clips.size());
 media2::ContentLibrary lib;int parse_errors=0,max_title=0,rating_sum=0;
 std::set<std::string> codecs;std::vector<std::string> order;
 if(!x.clips.empty())for(auto&tok:split(x.clips,';')){
  if(tok.empty())continue;
  auto f=split(tok,':');
  if(f.size()<6){parse_errors++;continue;}
  media2::MediaAsset a;
  a.id="clip"+std::to_string(order.size())+"-"+f[0];a.name=f[0];
  a.path="declared/"+f[0];a.folder="declared";
  auto kind=media2::mediaKindFromString(f[1]);
  if(!kind){parse_errors++;continue;}
  a.kind=*kind;
  try{a.durationSec=std::stod(f[2]);
   auto wh=split(f[3],'x');
   if(wh.size()==2){a.width=std::stoi(wh[0]);a.height=std::stoi(wh[1]);}
   a.codec=f[4];a.rating=std::stoi(f[5]);
   if(f.size()>6&&f[6]=="missing")a.missing=true;
   if(f.size()>7)a.playCount=std::stoull(f[7]);
  }catch(...){parse_errors++;continue;}
  if(a.durationSec<0||a.rating<0||a.rating>5){parse_errors++;continue;}
  a.tags={x.mode};a.proxy=x.proxy_policy=="proxy-ready"
   ?media2::ProxyState::Ready:media2::ProxyState::None;
  std::string err;
  if(!lib.add(a,&err)){parse_errors++;continue;}
  order.push_back(a.id);codecs.insert(a.codec);
  max_title=std::max(max_title,int(a.name.size()));
  rating_sum+=a.rating;
  if(a.healthy())s.healthy_count++;else s.missing_count++;}
 s.clip_count=int(order.size());
 s.unique_codecs=int(codecs.size());
 s.rating_mean_x10=s.clip_count?rating_sum*10/s.clip_count:0;
 media2::Playlist pl;pl.id="declared";pl.name=x.name;
 pl.assetIds=order;pl.loop=x.mode=="loop";pl.shuffle=x.mode=="shuffle";
 pl.shuffleSeed=42;pl.crossfadeSec=x.crossfade_ms/1000.0;
 auto play_order=pl.playOrder();
 double total=pl.totalDuration(lib.assets());
 s.total_duration_s=int(std::lround(total));
 double xf=s.clip_count>1?pl.crossfadeSec*(s.clip_count-1):0;
 s.effective_duration_s=int(std::lround(std::max(0.0,total-xf)));
 s.duplicate_count=0;
 for(auto&g:lib.duplicateGroups())s.duplicate_count+=int(g.size());
 media3::SearchIndex idx;idx.build(lib);
 s.search_hits=int(idx.query("kind:video").size());
 auto lst=lib.stats();
 bool caps_ok=s.clip_count<=x.clip_cap&&s.missing_count<=x.missing_cap
  &&max_title<=x.title_cap
  &&(x.codec_count==0||s.unique_codecs<=x.codec_count)
  &&s.effective_duration_s<=x.duration_budget_s&&parse_errors==0;
 s.budget_pct=x.duration_budget_s>0?int(std::clamp(std::lround(
  100.0*s.effective_duration_s/x.duration_budget_s),0L,100L)):100;
 s.rights_blocked=s.clip_count>0&&x.rights_flag==0;
 s.degraded=parse_errors>0||!caps_ok||s.budget_pct>80||x.cpu_load_pct>65
  ||x.clips.empty()||s.clip_count==0
  ||int(play_order.size())!=s.clip_count||int(lst.total)!=s.clip_count;
 s.seek_latency_us=int(std::lround((200.0+s.clip_count*40.0
  +s.total_duration_s*2.0+x.preload_clips*100.0)
  *(100+std::clamp(x.cpu_load_pct,0,100)+std::clamp(x.complexity_pct,0,100))/100.0));
 s.load_pct=std::clamp(x.cpu_load_pct+s.budget_pct/4
  +(s.seek_latency_us>10000?10:0),0,100);
 s.valid=s.playlist_ok=parse_errors==0&&s.clip_count>0&&!s.awaiting_decoder
  &&!s.rights_blocked&&caps_ok;
 s.safety_ok=s.playlist_ok&&x.output_enabled==0&&x.rights_flag!=0
  &&x.codec_count>=1&&x.confidence_pct>=50&&s.seek_latency_us<=10000
  &&x.mode!="audit"&&x.proxy_policy!="locked-down"&&s.missing_count==0;
 s.state=s.rights_blocked?"rights-blocked"
  :s.awaiting_decoder?"awaiting-decoder"
  :parse_errors>0?"parse-error":s.degraded?"degraded":"ready";
 s.code=s.awaiting_decoder?"no-decoder"
  :s.rights_blocked?"no-rights"
  :parse_errors>0?"parse-error":s.degraded?"caps-exceeded":"metadata-only";
 s.warnings=parse_errors;
 if(s.degraded)s.warnings++;
 if(s.budget_pct>80)s.warnings++;
 if(s.seek_latency_us>10000)s.warnings++;
 if(x.complexity_pct>85)s.warnings++;
 if(x.codec_count==0)s.warnings++;
 if(x.cpu_load_pct>65)s.warnings++;
 if(x.gapless_flag==0)s.warnings++;
 if(x.proxy_policy=="locked-down")s.warnings++;
 if(s.missing_count>0)s.warnings++;
 if(s.duplicate_count>0)s.warnings++;
 if(s.clip_count==0)s.warnings++;
 double sc=100;
 if(s.rights_blocked)sc-=55;
 if(s.awaiting_decoder)sc-=45;
 if(parse_errors>0)sc-=40;
 if(s.degraded)sc-=10;
 if(s.budget_pct>80)sc-=10;else if(s.budget_pct>50)sc-=5;
 if(s.seek_latency_us>10000)sc-=15;else if(s.seek_latency_us>5000)sc-=5;
 if(x.confidence_pct<50)sc-=12;
 if(x.complexity_pct>85)sc-=10;else if(x.complexity_pct>70)sc-=5;
 if(x.codec_count==0)sc-=4;
 if(!s.safety_ok)sc-=20;
 sc-=std::min(15,s.warnings*3);
 s.score=int(std::clamp(std::lround(sc),0L,100L));
 s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
 if(dcache.size()>20000)dcache.clear();
 Derived d;d.clip_count=s.clip_count;d.total=s.total_duration_s;d.eff=s.effective_duration_s;
 d.healthy=s.healthy_count;d.missing=s.missing_count;d.hits=s.search_hits;
 d.codecs=s.unique_codecs;d.dup=s.duplicate_count;d.rating=s.rating_mean_x10;
 d.parse_errors=parse_errors;d.max_title=max_title;
 d.order_ok=int(play_order.size())==s.clip_count?1:0;d.lib_total=int(lst.total);
 dcache.emplace(dkey,d);return s;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!mode_ok(x.mode))return fail(e,"mode sconosciuta (sequential/loop/shuffle/audit)");
 if(!proxy_ok(x.proxy_policy))
  return fail(e,"proxy sconosciuta (proxy-ready/original-only/preview-only/locked-down)");
 if(x.clip_cap<1||x.clip_cap>64)return fail(e,"clip cap fuori range 1..64");
 if(!duration_budget_ok(x.duration_budget_s))
  return fail(e,"duration budget fuori set dichiarato (60,120,300,600,900,1800,3600,7200)");
 if(x.crossfade_ms<0||x.crossfade_ms>5000)
  return fail(e,"crossfade fuori range 0..5000 ms");
 if(x.preload_clips<1||x.preload_clips>4)return fail(e,"preload fuori range 1..4 clip");
 if(x.missing_cap<0||x.missing_cap>7)return fail(e,"missing cap fuori range 0..7");
 if(x.layer_cap<1||x.layer_cap>64
    ||(x.layer_cap&(x.layer_cap-1))!=0)
  return fail(e,"layer cap fuori range 1..64 o non potenza di due");
 if(x.title_cap<1||x.title_cap>60)return fail(e,"title cap fuori range 1..60");
 if(x.codec_count<0||x.codec_count>8)return fail(e,"codec count fuori range 0..8");
 if(x.clips.size()>8192)return fail(e,"clips oltre 8192 caratteri nel modello registry");
 if(x.cpu_load_pct<0||x.cpu_load_pct>80)return fail(e,"carico cpu simulato fuori range 0..80");
 if(x.complexity_pct<0||x.complexity_pct>100)return fail(e,"complessita dichiarata fuori range 0..100");
 if(x.confidence_pct<0||x.confidence_pct>100)
  return fail(e,"confidenza dichiarata fuori range 0..100");
 if((x.rights_flag!=0&&x.rights_flag!=1)
    ||(x.decoder_present!=0&&x.decoder_present!=1)
    ||(x.gapless_flag!=0&&x.gapless_flag!=1))
  return fail(e,"flag rights/decoder/gapless devono essere 0|1");
 if((x.mode=="sequential"||x.mode=="shuffle")
    &&x.proxy_policy!="proxy-ready"&&x.proxy_policy!="preview-only")
  return fail(e,"sequential/shuffle richiede proxy proxy-ready o preview-only");
 if(x.mode=="audit"&&x.preload_clips>2)
  return fail(e,"audit: preload max 2 nel modello registry");
 if(x.proxy_policy=="locked-down"&&x.clip_cap>16)
  return fail(e,"locked-down: clip cap max 16 nel modello registry");
 if(x.gapless_flag==1&&x.rights_flag==0)
  return fail(e,"gapless dichiarato richiede rights nel modello registry");
 if(x.output_enabled!=0)
  return fail(e,"output_enabled deve restare 0 (TX OFF interlock)");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="plist-loop-concert";a.name="Concerto loop media";
 a.mode="loop";a.proxy_policy="proxy-ready";a.clip_cap=16;a.duration_budget_s=600;
 a.crossfade_ms=500;a.preload_clips=2;a.missing_cap=3;a.layer_cap=8;
 a.title_cap=24;a.codec_count=3;a.cpu_load_pct=2;
 a.complexity_pct=35;a.confidence_pct=90;
 a.clips="intro:video:30:1920x1080:hap:5;logo:image:5:1024x1024:png:4;loop:video:60:1920x1080:hap:5";
 a.favorite=true;a.tags={"concert","loop"};
 a.note="seed etichettato demo, metadata only nessun playback/output";
 Profile b;b.id="plist-seq-theatre";b.name="Teatro sequenza cue media";
 b.mode="sequential";b.proxy_policy="preview-only";b.clip_cap=24;b.duration_budget_s=900;
 b.crossfade_ms=1000;b.preload_clips=3;b.missing_cap=4;b.layer_cap=16;
 b.title_cap=32;b.codec_count=4;b.cpu_load_pct=3;
 b.complexity_pct=45;b.confidence_pct=88;
 b.clips="black:image:2:1920x1080:png:3;scene1:video:120:1920x1080:prores:5;scene2:video:90:1920x1080:prores:4";
 b.tags={"theatre","sequential"};
 Profile c;c.id="plist-audit-club";c.name="Club audit locked";
 c.mode="audit";c.proxy_policy="locked-down";c.clip_cap=8;c.duration_budget_s=300;
 c.crossfade_ms=0;c.preload_clips=1;c.missing_cap=2;c.layer_cap=4;
 c.title_cap=16;c.codec_count=1;c.cpu_load_pct=8;
 c.gapless_flag=0;c.complexity_pct=55;c.confidence_pct=70;
 c.clips="strobe:video:20:1280x720:hap:2;wash:video:40:1280x720:hap:3";
 c.tags={"club","audit"};
 profiles_={a,b,c};
 Profile tt=a;tt.id="tpl-concert";tt.name="Concert playlist";templates_.push_back(tt);
 tt=b;tt.id="tpl-theatre";tt.name="Theatre playlist";templates_.push_back(tt);
 tt=c;tt.id="tpl-club";tt.name="Club playlist";templates_.push_back(tt);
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
  else if(op=="clipcap")delta(q->clip_cap,1,64);
  else if(op=="durationbudget"){int v=snap_duration_budget(q->duration_budget_s,num);
      ok=v!=q->duration_budget_s;q->duration_budget_s=v;}
  else if(op=="crossfade")delta(q->crossfade_ms,0,5000);
  else if(op=="preload")delta(q->preload_clips,1,4);
  else if(op=="missingcap")delta(q->missing_cap,0,7);
  else if(op=="layercap"){int v=q->layer_cap;for(int k=0;k<num;k++)v*=2;for(int k=0;k<-num;k++)v/=2;v=std::clamp(v,1,64);ok=v!=q->layer_cap;q->layer_cap=v;}
  else if(op=="titlecap")delta(q->title_cap,1,60);
  else if(op=="codecs")delta(q->codec_count,0,8);
  else if(op=="cpuload")delta(q->cpu_load_pct,0,80);
  else if(op=="complexity")delta(q->complexity_pct,0,100);
  else if(op=="confidence")delta(q->confidence_pct,0,100);
  else if(op=="mode"){Profile cand=*q;cand.mode=std::string(arg);
      ok=mode_ok(arg)&&q->mode!=arg&&validate(cand);
      if(ok)q->mode=std::string(arg);}
  else if(op=="proxy"){Profile cand=*q;cand.proxy_policy=std::string(arg);
      ok=proxy_ok(arg)&&q->proxy_policy!=arg&&validate(cand);
      if(ok)q->proxy_policy=std::string(arg);}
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
   std::string hay=lower(x.id+" "+x.name+" "+x.mode+" "+x.proxy_policy+" "
                         +tags_str(x)+" "+x.note+" "+x.clips);
   if(hay.find(needle)==std::string::npos)continue;}
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].clip_cap;break;case 2:k=st.clip_count;break;
    case 3:k=st.score;break;case 4:k=o[i].duration_budget_s;break;
    case 5:k=st.seek_latency_us;break;default:k=0;}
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
  if(s.rights_blocked)o.push_back(x.id+": rights non dichiarati o locked-down con clip (intent bloccato)");
  if(s.awaiting_decoder)o.push_back(x.id+": nessun decoder dichiarato (awaiting-decoder)");
  if(s.degraded)o.push_back(x.id+": playlist degradata (parse/caps/budget media)");
  if(s.missing_count>0)o.push_back(x.id+": clip missing/unhealthy nel registry");
  if(x.duration_budget_s>3600)o.push_back(x.id+": duration budget >3600s (playlist lunga)");
  if(x.clips.empty())o.push_back(x.id+": clips vuote");
  if(s.clip_count==0&&x.mode!="audit")o.push_back(x.id+": nessuna clip in playlist");
  if(s.seek_latency_us>10000)o.push_back(x.id+": latenza seek stimata >10ms");
  if(s.budget_pct>80)o.push_back(x.id+": duration budget usato >80%");
  if(x.complexity_pct>85)o.push_back(x.id+": complessita dichiarata >85%");
  if(x.codec_count==0)o.push_back(x.id+": nessun codec dichiarato");
  if(x.confidence_pct<50)o.push_back(x.id+": confidenza <50% (stage bloccato)");
  if(!s.safety_ok)o.push_back(x.id+": safety gate media non verificato");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");
  if(!combos.insert(x.mode+"/"+x.proxy_policy+"/"+std::to_string(x.clip_cap)).second)
   o.push_back(x.id+": combo mode/proxy/clip-cap duplicata nel registry");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,mode,proxy,clip_cap,duration_budget_s,crossfade_ms,preload_clips,missing_cap,layer_cap,state,active,clip_count,degraded,awaiting_decoder,playlist_ok,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | mode | clip_cap | state | grade |\n|---|---|---|---|---|---|\n";
 else o<<"PLISTDEPTH REPORT (registry, intent only, media2/media3 metadata, "
         "no output, TX OFF)\n";
 for(auto&x:profiles_){auto s=stats(x);char buf[1024];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%s,%d,%d,%d,%d,%d,%d,%s,%s,%d,%d,%d,%d,%d,%s,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.mode.c_str(),x.proxy_policy.c_str(),
   x.clip_cap,x.duration_budget_s,x.crossfade_ms,x.preload_clips,x.missing_cap,
   x.layer_cap,s.state.c_str(),s.active.c_str(),
   s.clip_count,s.degraded?1:0,s.awaiting_decoder?1:0,
   s.playlist_ok?1:0,s.score,s.grade.c_str(),
   x.locked?1:0,x.favorite?1:0,tags_str(x).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %d | %s | %s |\n",
   x.id.c_str(),x.name.c_str(),x.mode.c_str(),x.clip_cap,
   s.state.c_str(),s.grade.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s mode=%s proxy=%s clipcap%d durationbudget=%d crossfade=%d preload=%d missingcap=%d layercap=%d state=%s active=%s clip_count=%d degraded=%d awaitingDecoder=%d playlistOk=%d score=%d%s%s%s\n",
   x.id.c_str(),x.name.c_str(),x.mode.c_str(),x.proxy_policy.c_str(),
   x.clip_cap,x.duration_budget_s,x.crossfade_ms,x.preload_clips,x.missing_cap,
   x.layer_cap,s.state.c_str(),s.active.c_str(),
   s.clip_count,s.degraded?1:0,s.awaiting_decoder?1:0,
   s.playlist_ok?1:0,s.score,s.grade.c_str(),
   x.locked?" locked":"",s.rights_blocked?" RIGHTS-BLOCKED":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-PLISTDEPTH-2\n";
 o<<"safety txOff=1 intentOnly=1 metadataOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-PLISTDEPTH-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-PLISTDEPTH-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-PLISTDEPTH-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-PLISTDEPTH-2"))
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
  <<" metadataOnly=1 txOff=1";
 for(auto&x:profiles_){auto s=stats(x);
  o<<"\n"<<x.id<<" mode "<<x.mode<<" clipcap"<<x.clip_cap
   <<" state "<<s.state<<" proxy_policy "<<s.active
   <<" clip_count "<<s.clip_count<<" degraded "<<(s.degraded?1:0)
   <<" grade "<<s.grade<<(s.rights_blocked?" rights_blocked":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*mode,*policy;int clip_cap,duration,crossfade,preload_clips;};
 static const Base bases[]={
  {"concert","loop","proxy-ready",16,600,500,2},
  {"theatre","sequential","preview-only",24,900,1000,3},
  {"club","audit","locked-down",8,300,0,1},
  {"broadcast","shuffle","preview-only",16,900,250,2},
  {"corporate","loop","proxy-ready",8,600,500,1},
  {"worship","sequential","preview-only",16,600,750,2},
  {"festival","shuffle","preview-only",24,1800,250,2},
  {"custom","loop","proxy-ready",16,600,500,2}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" playlist";x.mode=bs->mode;
  x.proxy_policy=bs->policy;x.clip_cap=bs->clip_cap;
  x.duration_budget_s=bs->duration;
  x.title_cap=24;x.codec_count=3;
  x.crossfade_ms=std::clamp(bs->crossfade+(variant%3)*250,0,5000);
  x.preload_clips=bs->preload_clips;
  x.complexity_pct=std::clamp(25+energy/2,0,100);
  x.confidence_pct=std::clamp(50+energy/3,0,100);
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.clips="ai-"+std::string(bs->name)+"-a:video:"+std::to_string(30+variant*5)+":1920x1080:hap:5;ai-"+std::string(bs->name)+"-b:video:45:1920x1080:hap:4;logo:image:5:1024x1024:png:4";
  x.note="proposta AI deterministica, playlist metadata da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&tg:x.tags)if(std::find(q.tags.begin(),q.tags.end(),tg)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(s.rights_blocked)score-=40;
  if(s.awaiting_decoder)score-=40;
  if(s.degraded)score-=15;
  if(!s.safety_ok)score-=30;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "mode/proxy scopo + tag preferiti + fit duration/latenza stimata"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.rights_blocked?" rights_blocked":"")
  <<" mode "<<p.profile.mode<<" clipcap"<<p.profile.clip_cap
  <<" state "<<s.state<<" proxy_policy "<<s.active
  <<" clip_count "<<s.clip_count<<" degraded "<<(s.degraded?1:0)
  <<" playlist_ok "<<(s.playlist_ok?1:0)
  <<" grade "<<s.grade<<" score "<<p.score
  <<" metadataOnly=1 txOff=1";return o.str();}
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
  <<" envelope=clip cap 1..64, duration budget set dichiarato, crossfade 0..5000ms, "
    "clip/durata/health su media2 Playlist+ContentLibrary e media3 SearchIndex reali, "
    "metadata only (nessun file aperto/decodificato, nessun playback), "
    "intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(s.rights_blocked)return fail(e,"rights non dichiarati o locked-down: intent rifiutato");
 if(s.awaiting_decoder)return fail(e,"nessun decoder dichiarato: intent rifiutato");
 if(s.seek_latency_us>10000)return fail(e,"latenza seek stimata >10ms: intent rifiutato, correggi profilo");
 if(q->confidence_pct<50)return fail(e,"confidenza <50%: intent rifiutato");
 if(q->mode=="audit"||s.clip_count==0)return fail(e,"audit o nessuna clip: stage rifiutato");
 if(!s.safety_ok)return fail(e,"safety gate media non verificato: intent rifiutato");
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
  "{\"txOff\":true,\"metadataOnly\":true,\"count\":%zu,\"shown\":%zu,"
  "\"staged\":\"%s\",\"profiles\":[",
  profiles_.size(),rows.size(),jesc(staged_).c_str());
 o+=buf;
 for(size_t i=0;i<rows.size();i++){auto&x=rows[i];auto s=stats(x);
  if(i)o+=',';
  std::snprintf(buf,sizeof buf,
   "{\"id\":\"%s\",\"name\":\"%s\",\"kind\":\"%s\",\"mode\":\"%s\","
   "\"proxy_policy\":\"%s\",\"clip_cap\":%d,\"durationBudgetS\":%d,\"crossfadeMs\":%d,"
   "\"preload_clips\":%d,\"missing_cap\":%d,\"layerCap\":%d,"
   "\"titleCap\":%d,\"codec_count\":%d,\"cpuLoadPct\":%d,\"complexityPct\":%d,\"confidencePct\":%d,"
   "\"rightsFlag\":%d,\"decoderPresent\":%d,\"gaplessFlag\":%d,\"outputEnabled\":%d,"
   "\"locked\":%s,\"favorite\":%s,\"note\":\"%s\",\"clips\":\"%s\",\"tags\":[",
   jesc(x.id).c_str(),jesc(x.name).c_str(),jesc(x.mode).c_str(),
   jesc(x.mode).c_str(),jesc(x.proxy_policy).c_str(),x.clip_cap,x.duration_budget_s,
   x.crossfade_ms,x.preload_clips,x.missing_cap,x.layer_cap,
   x.title_cap,x.codec_count,x.cpu_load_pct,x.complexity_pct,
   x.confidence_pct,x.rights_flag,x.decoder_present,x.gapless_flag,
   x.output_enabled,
   x.locked?"true":"false",x.favorite?"true":"false",jesc(x.note).c_str(),jesc(x.clips).c_str());
  o+=buf;
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';o+='"';o+=jesc(x.tags[k]);o+='"';}
  std::snprintf(buf,sizeof buf,
   "],\"valid\":%s,\"state\":\"%s\",\"active\":\"%s\",\"code\":\"%s\","
   "\"clip_count\":%d,\"degraded\":%s,\"awaitingDecoder\":%s,"
   "\"rightsBlocked\":%s,\"playlistOk\":%s,\"safetyOk\":%s,\"totalDurationS\":%d,\"budgetPct\":%d,\"loadPct\":%d,\"seekLatencyUs\":%d,\"clipsBytes\":%d,\"healthyCount\":%d,\"searchHits\":%d,\"uniqueCodecs\":%d,\"missingCount\":%d,\"effectiveDurationS\":%d,\"duplicateCount\":%d,\"ratingMeanX10\":%d,"
   "\"warnings\":%d,\"score\":%d,\"grade\":\"%s\"}",
   s.valid?"true":"false",jesc(s.state).c_str(),jesc(s.active).c_str(),
   jesc(s.code).c_str(),s.clip_count,s.degraded?"true":"false",
   s.awaiting_decoder?"true":"false",
   s.rights_blocked?"true":"false",s.playlist_ok?"true":"false",
   s.safety_ok?"true":"false",
   s.total_duration_s,s.budget_pct,s.load_pct,s.seek_latency_us,s.clips_bytes,
   s.healthy_count,s.search_hits,s.unique_codecs,s.missing_count,s.effective_duration_s,s.duplicate_count,s.rating_mean_x10,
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
} // namespace lumen::plistdepth

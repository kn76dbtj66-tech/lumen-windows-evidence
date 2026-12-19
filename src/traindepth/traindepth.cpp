#include "lumen/traindepth/traindepth.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <charconv>
#include <functional>
#include <set>
#include <sstream>
#include <unordered_map>
#include <array>
#include <cstdint>
#include <map>
namespace lumen::traindepth {
namespace {
std::string lower(std::string s){for(char&c:s)c=char(std::tolower((unsigned char)c));return s;}
bool has(std::string_view h,std::string_view n){
 if(n.empty())return true;
 if(n.size()>h.size())return false;
 char first=char(std::tolower((unsigned char)n[0]));
 for(size_t i=0;i+n.size()<=h.size();i++){
  if(std::tolower((unsigned char)h[i])!=first)continue;
  bool ok=true;
  for(size_t k=1;k<n.size();k++)
   if(std::tolower((unsigned char)h[i+k])!=std::tolower((unsigned char)n[k])){ok=false;break;}
  if(ok)return true;}
 return false;}
std::string esc(std::string_view s){std::string o;char b[4];for(unsigned char c:s){
 if(std::isalnum(c)||c=='-'||c=='_'||c=='.')o+=char(c);
 else{std::snprintf(b,sizeof b,"%%%02X",c);o+=b;}}return o;}
int hexv(char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;}
std::string unesc(std::string_view s){std::string o;o.reserve(s.size());
 for(size_t i=0;i<s.size();i++){
 if(s[i]=='%'&&i+2<s.size()&&hexv(s[i+1])>=0&&hexv(s[i+2])>=0){
  o+=char(hexv(s[i+1])*16+hexv(s[i+2]));i+=2;}
 else o+=s[i];}return o;}
void esc_into(std::string&o,std::string_view s){
 static const char* hex="0123456789ABCDEF";
 for(unsigned char c:s){if(std::isalnum(c)||c=='-'||c=='_'||c=='.')o+=char(c);
 else{o+='%';o+=hex[c>>4];o+=hex[c&15];}}}
void jesc_into(std::string&o,std::string_view s){char b[8];
 for(unsigned char c:s){if(c=='"'||c=='\\'){o+='\\';o+=char(c);}
 else if(c=='\n')o+="\\n";else if(c=='\t')o+="\\t";else if(c=='\r')o+="\\r";
 else if(c<0x20){std::snprintf(b,sizeof b,"\\u%04x",c);o+=b;}else o+=char(c);}}
std::vector<std::string> split(std::string_view s,char d){std::vector<std::string>o;size_t a=0;
 while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));
 if(p==std::string_view::npos)break;
 a=p+1;}return o;}
std::vector<std::string_view> split_sv(std::string_view s,char d){
 std::vector<std::string_view>o;size_t a=0;
 while(true){size_t p=s.find(d,a);o.push_back(s.substr(a,p==std::string_view::npos?p:p-a));
  if(p==std::string_view::npos)break;
  a=p+1;}return o;}
int stoi_sv(std::string_view v){int out=0;
 auto r=std::from_chars(v.data(),v.data()+v.size(),out);
 if(r.ec!=std::errc())throw std::invalid_argument("int");
 return out;}
std::string tags_str(const Profile&x){std::string o;for(size_t i=0;i<x.tags.size();i++){if(i)o+=",";o+=x.tags[i];}return o;}
bool fail(std::string*e,const char*m){if(e)*e=m;return false;}
bool mode_ok_fn(std::string_view k){return k=="sgd"||k=="adam"
 ||k=="early-stop"||k=="eval-only";}
bool policy_ok(std::string_view k){return k=="reproducible"||k=="locked-down"
 ||k=="strict-provenance"||k=="explore";}
std::uint64_t fnv(std::string_view s,std::uint64_t h=1469598103934665603ULL){
 for(unsigned char c:s){h^=c;h*=1099511628211ULL;}return h;}
std::string hex64(std::uint64_t h){char b[17];
 std::snprintf(b,sizeof b,"%016llx",(unsigned long long)h);return b;}
const int kMemoryKb[]={256,512,1024,2048,4096,8192,16384,32768};
bool memory_ok(int r){for(int v:kMemoryKb)if(v==r)return true;return false;}
int snap_memory(int r,int steps){int i=3;for(int k=0;k<8;k++)if(kMemoryKb[k]==r)i=k;
 return kMemoryKb[std::clamp(i+steps,0,7)];}
std::string line_of(const Profile&x){std::string o;o.reserve(160+x.stream.size());
 o+="profile ";esc_into(o,x.id);o+=' ';esc_into(o,x.name);o+=' ';
 esc_into(o,x.mode);o+=' ';esc_into(o,x.policy);
 auto num=[&](int v){o+=' ';o+=std::to_string(v);};
 num(x.sample_cap);num(x.memory_kb);num(x.deadline_ms);num(x.workers);
 num(x.label_cap);num(x.group_cap);num(x.epoch_budget);
 num(x.source_count);num(x.noise_pct);num(x.shift_pct);
 num(x.confidence_pct);num(x.provenance_flag);num(x.dataset_present);
 num(x.train_flag);num(x.output_enabled);
 num(x.locked?1:0);num(x.favorite?1:0);
 o+=' ';esc_into(o,tags_str(x));o+=' ';esc_into(o,x.note);
 o+=' ';esc_into(o,x.stream);
 num(x.seed);return o;}
bool parse_line(const std::vector<std::string_view>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:23u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.mode=unesc(t[i++]);
 if(v1){x.sample_cap=stoi_sv(t[i++]);x.memory_kb=stoi_sv(t[i++]);
  x.deadline_ms=stoi_sv(t[i++]);x.workers=stoi_sv(t[i++]);return true;}
 x.policy=unesc(t[i++]);x.sample_cap=stoi_sv(t[i++]);
 x.memory_kb=stoi_sv(t[i++]);x.deadline_ms=stoi_sv(t[i++]);
 x.workers=stoi_sv(t[i++]);x.label_cap=stoi_sv(t[i++]);
 x.group_cap=stoi_sv(t[i++]);x.epoch_budget=stoi_sv(t[i++]);
 x.source_count=stoi_sv(t[i++]);x.noise_pct=stoi_sv(t[i++]);
 x.shift_pct=stoi_sv(t[i++]);x.confidence_pct=stoi_sv(t[i++]);
 x.provenance_flag=stoi_sv(t[i++]);x.dataset_present=stoi_sv(t[i++]);
 x.train_flag=stoi_sv(t[i++]);x.output_enabled=stoi_sv(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);if(i<t.size())x.stream=unesc(t[i++]);
 if(i<t.size())x.seed=stoi_sv(t[i++]);
 return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.mode+"|"+x.policy
 +"|"+std::to_string(x.sample_cap)+"|"+std::to_string(x.memory_kb)
 +"|"+std::to_string(x.deadline_ms)+"|"+std::to_string(x.workers)
 +"|"+std::to_string(x.train_flag)+"|"+std::to_string(x.seed)+"|"+x.stream;}
} // namespace
Stats stats(const Profile&x){
 static std::unordered_map<std::string,Stats> cache;
 // Cache key excludes cheap post-adjusted fields (deadline/
 // workers/noise/shift/confidence): derivation is the real
 // split+train probe, finish() recomputes est/load/warnings/
 // score/safety from declared fields.
 std::string key=x.mode+"|"+x.policy+"|"+std::to_string(x.sample_cap)
  +"|"+std::to_string(x.memory_kb)
  +"|"+std::to_string(x.label_cap)
  +"|"+std::to_string(x.group_cap)+"|"+std::to_string(x.epoch_budget)
  +"|"+std::to_string(x.source_count)+"|"+std::to_string(x.seed)
  +"|"+std::to_string(x.provenance_flag)+"|"+std::to_string(x.dataset_present)
  +"|"+std::to_string(x.train_flag)+"|"+std::to_string(x.output_enabled)
  +"|"+x.stream;
 auto finish=[&](Stats st){
  st.degraded=st.parse_errors>0||st.label_errors>0||!st.caps_ok
   ||st.budget_pct>80||x.noise_pct>65||st.shift_alarm||st.underfit
   ||(x.mode!="eval-only"&&st.sample_count==0);
  st.est_train_us=x.mode=="eval-only"?50:int(std::lround(
   (60.0+double(st.epochs_run)*std::max(1,st.train_count)*8.0
     /std::max(1,x.workers))
   *(100+std::clamp(x.noise_pct,0,80)+std::clamp(x.shift_pct,0,100))/100.0));
  st.load_pct=std::clamp(x.noise_pct+st.budget_pct/4
   +(st.est_train_us>10000?10:0),0,100);
  st.valid=st.mode_ok=st.parse_errors==0&&!st.awaiting_dataset
   &&!st.provenance_blocked&&st.caps_ok&&st.sample_count>0
   &&(x.mode=="eval-only"||st.train_count>0);
  st.safety_ok=st.mode_ok&&x.output_enabled==0&&x.provenance_flag!=0
   &&x.source_count>=1&&x.confidence_pct>=50&&st.est_train_us<=10000
   &&x.mode!="eval-only"&&x.policy!="locked-down"
   &&st.label_conflicts==0&&st.label_errors==0&&!st.underfit
   &&st.test_count>0&&st.val_count>0;
  if(!st.shift_alarm)st.repro_state=x.shift_pct>70?"shift-watch":"reproducible";
  st.state=st.provenance_blocked?"provenance-blocked"
   :st.awaiting_dataset?"awaiting-dataset"
   :st.parse_errors>0?"parse-error"
   :x.mode=="eval-only"?"eval-only"
   :st.underfit?"underfit"
   :st.degraded?"degraded":"ready";
  st.code=st.awaiting_dataset?"no-dataset"
   :st.provenance_blocked?"no-provenance"
   :st.parse_errors>0?"parse-error"
   :x.mode=="eval-only"?"eval-only"
   :st.degraded?"quality-caps":"registry-only";
  st.warnings=st.parse_errors+st.label_errors;
  if(st.degraded)st.warnings++;
  if(st.budget_pct>80)st.warnings++;
  if(st.est_train_us>10000)st.warnings++;
  if(x.shift_pct>85)st.warnings++;
  if(x.source_count==0)st.warnings++;
  if(x.noise_pct>65)st.warnings++;
  if(x.train_flag==0&&x.mode!="eval-only")st.warnings++;
  if(x.policy=="locked-down")st.warnings++;
  if(st.label_conflicts>0)st.warnings++;
  if(st.sample_count==0&&x.mode!="eval-only")st.warnings++;
  if(st.test_count==0&&st.sample_count>0)st.warnings++;
  double sc=100;
  if(st.provenance_blocked)sc-=55;
  if(st.awaiting_dataset)sc-=45;
  if(st.parse_errors>0)sc-=40;
  if(st.label_errors>0)sc-=std::min(30,st.label_errors*10);
  if(st.degraded)sc-=10;
  if(st.budget_pct>80)sc-=10;else if(st.budget_pct>50)sc-=5;
  if(st.est_train_us>10000)sc-=15;else if(st.est_train_us>5000)sc-=5;
  if(x.confidence_pct<50)sc-=12;
  if(x.shift_pct>85)sc-=10;else if(x.shift_pct>70)sc-=5;
  if(x.source_count==0)sc-=4;
  if(!st.safety_ok)sc-=20;
  sc-=std::min(15,st.warnings*3);
  st.score=int(std::clamp(std::lround(sc),0L,100L));
  st.grade=st.score>=90?"A":st.score>=75?"B":st.score>=60?"C":st.score>=40?"D":"F";
  return st;};
 auto hit=cache.find(key);if(hit!=cache.end())return finish(hit->second);
 Stats st;st.active=x.policy;st.stream_bytes=int(x.stream.size());
 st.awaiting_dataset=x.mode!="eval-only"&&x.dataset_present==0;
 // Real offline training derivation from declared samples
 // (registry/model only: synthetic/declared, never applied).
 struct Sample{std::array<double,6> f;double y=0;std::string creator,section;};
 std::vector<Sample> samples;
 std::set<std::string> creators,sections,tokens;
 std::map<std::string,double> feat_target;
 int parse_errors=0,dups=0,conflicts=0;
 auto pct=[&](const std::string&v,int&out){try{size_t u=0;out=std::stoi(v,&u);
   if(u!=v.size())return false;}catch(...){return false;}
  return out>=0&&out<=100;};
 if(!x.stream.empty())for(auto&tok:split(x.stream,';')){
  if(tok.empty())continue;
  if(!tokens.insert(tok).second)dups++;
  auto f=split(tok,':');int v[7]={0,0,0,0,0,0,0};bool ok=f.size()>=9&&!f[0].empty();
  for(int k=0;ok&&k<7;k++)ok=pct(f[2+k],v[k]);
  if(!ok){parse_errors++;continue;}
  Sample s;s.creator=f[0];s.section=f[1];
  for(int k=0;k<6;k++)s.f[k]=v[k]/100.0;
  s.y=v[6]/100.0;
  std::string fk;for(int k=0;k<6;k++)fk+=std::to_string(v[k])+",";
  auto it=feat_target.find(fk);
  if(it==feat_target.end())feat_target[fk]=s.y;
  else if(std::abs(it->second-s.y)>0.20)conflicts++;
  creators.insert(f[0]);sections.insert(f[1]);samples.push_back(s);}
 // Split by creator: seeded hash, a creator never leaks across splits.
 std::vector<Sample> train,val,test;
 for(auto&s:samples){
  std::uint64_t h=fnv(std::to_string(x.seed)+"|"+s.creator);
  int bucket=int(h%10);
  (bucket<6?train:bucket<8?val:test).push_back(s);}
 bool no_heldout=false;
 if(train.empty()&&!samples.empty()){train=samples;val.clear();test.clear();
  no_heldout=true;}
 // Deterministic tiny linear model, seeded init + shuffle.
 std::uint64_t rng=fnv("init|"+std::to_string(x.seed)+"|"+x.mode);
 auto rnd=[&](){rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;
  return double(rng%100000)/100000.0;};
 std::array<double,7> w{};for(auto&v:w)v=(rnd()-0.5)*0.1;
 auto predict=[&](const std::array<double,7>&ww,const Sample&s){
  double o=ww[6];for(int k=0;k<6;k++)o+=ww[k]*s.f[k];return o;};
 auto mae=[&](const std::array<double,7>&ww,const std::vector<Sample>&set){
  if(set.empty())return 0.0;
  double a=0;for(auto&s:set)a+=std::abs(predict(ww,s)-s.y);
  return a/double(set.size());};
 int epochs=0;bool early=false;
 if(x.mode!="eval-only"&&!train.empty()){
  int budget=x.epoch_budget;
  if(x.policy=="locked-down")budget=std::min(budget,5);
  double lr=(x.mode=="sgd"?0.10:0.05)*(x.policy=="explore"?1.5:1.0);
  std::array<double,7> m{},vv{},best=w;
  double best_val=mae(w,val.empty()?train:val);int patience=0;
  std::vector<size_t> idx(train.size());
  for(size_t i=0;i<idx.size();i++)idx[i]=i;
  for(int ep=0;ep<budget;ep++){
   epochs++;
   rng=fnv("shuffle|"+std::to_string(x.seed)+"|"+std::to_string(ep));
   for(size_t i=idx.size();i>1;i--){
    size_t j=size_t(rnd()*double(i));if(j>=i)j=i-1;
    std::swap(idx[i-1],idx[j]);}
   double cur_lr=lr/(1.0+0.05*ep);
   for(size_t ii:idx){auto&s=train[ii];
    double err=predict(w,s)-s.y;
    for(int k=0;k<7;k++){
     double g=2*err*(k<6?s.f[k]:1.0)+1e-4*w[k];
     if(x.mode=="sgd")w[k]-=cur_lr*g;
     else{m[k]=0.9*m[k]+0.1*g;vv[k]=0.999*vv[k]+0.001*g*g;
      double mh=m[k]/0.1,vh=vv[k]/0.001;
      w[k]-=cur_lr*mh/(std::sqrt(vh)+1e-8);}}}
   if(x.mode=="early-stop"&&!val.empty()){
    double vm=mae(w,val);
    if(vm<best_val-1e-6){best_val=vm;best=w;patience=0;}
    else if(++patience>=3){early=true;w=best;break;}}}}
 const std::vector<Sample>& eval=!test.empty()?test:(!val.empty()?val:train);
 double eval_mae=mae(w,eval),train_mae=mae(w,train),val_mae=mae(w,val);
 double mean_y=0;for(auto&s:train)mean_y+=s.y;
 if(!train.empty())mean_y/=double(train.size());
 double base_mae=0,mse=0;int within=0;
 for(auto&s:eval){base_mae+=std::abs(mean_y-s.y);
  double e=predict(w,s)-s.y;mse+=e*e;if(std::abs(e)<=0.15)within++;}
 if(!eval.empty()){base_mae/=double(eval.size());mse/=double(eval.size());}
 double norm=0;for(auto v:w)norm+=v*v;norm=std::sqrt(norm);
 st.sample_count=int(samples.size());
 st.train_count=int(train.size());
 st.val_count=int(val.size());
 st.test_count=int(test.size());
 st.unique_groups=int(creators.size());
 st.epochs_run=epochs;st.early_stopped=early;
 st.label_conflicts=conflicts;
 st.label_errors=dups+conflicts;
 st.mae_x1000=int(std::lround(1000*eval_mae));
 st.baseline_mae_x1000=int(std::lround(1000*base_mae));
 st.loss_x1000=int(std::lround(1000*mse));
 st.accuracy_pct=eval.empty()?0:int(std::lround(
  100.0*within/double(eval.size())));
 st.weight_norm_x100=int(std::lround(100*norm));
 st.split_state=no_heldout?"no-heldout"
  :(test.empty()?"train/val":"train/val/test");
 st.underfit=x.mode=="eval-only"||st.train_count<4
  ||(!eval.empty()&&eval_mae>base_mae);
 st.shift_alarm=x.shift_pct>85
  ||(!val.empty()&&val_mae>train_mae+0.25);
 st.repro_state=st.shift_alarm?"shift-alarm":"reproducible";
 std::uint64_t rh=fnv(std::to_string(x.seed)+"|"+x.mode+"|"+x.policy
  +"|"+x.stream);
 for(auto v:w)rh=fnv(std::to_string(std::llround(v*1000000.0))+",",rh);
 st.repro_hash=hex64(rh);
 st.memory_used_kb=int(x.stream.size()/1024)+st.sample_count*2+16;
 st.parse_errors=parse_errors;
 bool caps_ok=st.sample_count<=x.sample_cap
  &&conflicts<=x.label_cap
  &&int(creators.size())<=x.group_cap
  &&st.memory_used_kb<=x.memory_kb&&parse_errors==0;
 st.caps_ok=caps_ok;
 st.budget_pct=x.memory_kb>0?int(std::clamp(std::lround(
  100.0*st.memory_used_kb/x.memory_kb),0L,100L)):100;
 st.provenance_blocked=st.sample_count>0&&x.provenance_flag==0;
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,st);return finish(st);}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!mode_ok_fn(x.mode))return fail(e,"mode sconosciuto (sgd/adam/early-stop/eval-only)");
 if(!policy_ok(x.policy))
  return fail(e,"policy sconosciuta (reproducible/strict-provenance/explore/locked-down)");
 if(x.sample_cap<8||x.sample_cap>512)return fail(e,"sample cap fuori range 8..512");
 if(!memory_ok(x.memory_kb))
  return fail(e,"memory cap fuori set dichiarato (256,512,1024,2048,4096,8192,16384,32768) KB");
 if(x.deadline_ms<0||x.deadline_ms>30000)
  return fail(e,"deadline fuori range 0..30000 ms");
 if(x.workers<1||x.workers>16)return fail(e,"workers fuori range 1..16");
 if(x.label_cap<0||x.label_cap>7)return fail(e,"label cap fuori range 0..7");
 if(x.group_cap<1||x.group_cap>64
    ||(x.group_cap&(x.group_cap-1))!=0)
  return fail(e,"group cap fuori range 1..64 o non potenza di due");
 if(x.epoch_budget<1||x.epoch_budget>60)return fail(e,"epoch budget fuori range 1..60");
 if(x.source_count<0||x.source_count>8)return fail(e,"source count fuori range 0..8");
 if(x.seed<0||x.seed>99999)return fail(e,"seed fuori range 0..99999");
 if(x.stream.size()>8192)return fail(e,"stream oltre 8192 caratteri nel modello registry");
 if(x.noise_pct<0||x.noise_pct>80)return fail(e,"noise dichiarato fuori range 0..80");
 if(x.shift_pct<0||x.shift_pct>100)return fail(e,"shift dichiarato fuori range 0..100");
 if(x.confidence_pct<0||x.confidence_pct>100)
  return fail(e,"confidenza dichiarata fuori range 0..100");
 if((x.provenance_flag!=0&&x.provenance_flag!=1)
    ||(x.dataset_present!=0&&x.dataset_present!=1)
    ||(x.train_flag!=0&&x.train_flag!=1))
  return fail(e,"flag provenance/dataset/train devono essere 0|1");
 if(x.mode=="eval-only"&&x.train_flag!=0)
  return fail(e,"eval-only: train deve essere 0 nel modello registry");
 if((x.mode=="adam"||x.mode=="early-stop")&&x.group_cap<4)
  return fail(e,"adam/early-stop richiede group cap >=4 (split per creator)");
 if(x.mode=="early-stop"&&x.deadline_ms==0)
  return fail(e,"early-stop: deadline deve essere >0 nel modello registry");
 if(x.policy=="locked-down"&&(x.sample_cap>64||x.epoch_budget>10))
  return fail(e,"locked-down: sample cap max 64, epoch max 10 nel modello registry");
 if(x.policy=="strict-provenance"&&x.provenance_flag==0)
  return fail(e,"strict-provenance richiede provenance dichiarata nel modello registry");
 if(x.train_flag==1&&x.dataset_present==0&&x.mode!="eval-only")
  return fail(e,"training dichiarato richiede dataset nel modello registry");
 if(x.output_enabled!=0)
  return fail(e,"output_enabled deve restare 0 (TX OFF interlock)");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="train-adam-concert";a.name="Concert adam riproducibile";
 a.mode="adam";a.policy="reproducible";a.sample_cap=128;a.memory_kb=2048;
 a.deadline_ms=12000;a.workers=4;a.label_cap=2;a.group_cap=16;
 a.epoch_budget=30;a.source_count=5;a.noise_pct=2;
 a.shift_pct=35;a.confidence_pct=90;a.seed=7;
 a.stream="alpha:chorus:25:40:30:30:15:0:25;alpha:verse:48:53:49:47:26:7:42;alpha:bridge:71:66:68:64:37:14:59;bravo:verse:42:51:37:43:34:5:38;bravo:bridge:65:64:56:60:45:12:55;bravo:drop:88:77:75:77:56:19:72;charlie:bridge:59:62:44:56:53:10:51;charlie:drop:82:75:63:73:64:17:67;charlie:intro:35:88:82:90:75:24:46;delta:drop:76:73:51:69:72:15:63;delta:intro:29:86:70:86:83:22:42;delta:outro:52:44:89:38:19:29:37;echo:intro:93:84:58:82:16:20:76;echo:outro:46:42:77:34:27:27:33;echo:chorus:69:55:36:51:38:34:49;foxtrot:outro:40:40:65:30:35:25:28;foxtrot:chorus:63:53:84:47:46:32:45;foxtrot:verse:86:66:43:64:57:39:62;golf:chorus:57:51:72:43:54:30:41;golf:verse:80:64:31:60:65:37:58;golf:bridge:33:77:50:77:76:4:44;hotel:verse:74:62:79:56:73:35:54;hotel:bridge:27:75:38:73:84:2:40;hotel:drop:50:88:57:90:20:9:57";
 a.favorite=true;a.tags={"concert","adam"};
 a.note="seed demo, campioni dichiarati/sintetici, pesi mai applicati";
 Profile b;b.id="train-earlystop-theatre";b.name="Teatro early-stop";
 b.mode="early-stop";b.policy="strict-provenance";b.sample_cap=128;b.memory_kb=1024;
 b.deadline_ms=8000;b.workers=2;b.label_cap=3;b.group_cap=8;
 b.epoch_budget=40;b.source_count=5;b.noise_pct=3;
 b.shift_pct=45;b.confidence_pct=88;b.seed=13;
 b.stream="india:chorus:30:40:30:30:15:0:28;india:verse:53:53:49:47:26:7:45;india:bridge:76:66:68:64:37:14:62;juliet:verse:47:51:37:43:34:5:41;juliet:bridge:70:64:56:60:45:12:58;juliet:drop:93:77:75:77:56:19:74;kilo:bridge:64:62:44:56:53:10:53;kilo:drop:87:75:63:73:64:17:70;kilo:intro:40:88:82:90:75:24:48;lima:drop:81:73:51:69:72:15:66;lima:intro:34:86:70:86:83:22:44;lima:outro:57:44:89:38:19:29:39;mike:intro:28:84:58:82:16:20:40;mike:outro:51:42:77:34:27:27:35;mike:chorus:74:55:36:51:38:34:52;november:outro:45:40:65:30:35:25:31;november:chorus:68:53:84:47:46:32:48;november:verse:91:66:43:64:57:39:65";
 b.tags={"theatre","early-stop"};
 Profile c;c.id="train-eval-club";c.name="Club eval-only locked";
 c.mode="eval-only";c.policy="locked-down";c.sample_cap=64;c.memory_kb=256;
 c.deadline_ms=0;c.workers=1;c.label_cap=0;c.group_cap=4;
 c.epoch_budget=5;c.source_count=3;c.noise_pct=8;
 c.train_flag=0;c.shift_pct=55;c.confidence_pct=70;c.seed=11;
 c.stream="oscar:chorus:34:40:30:30:15:0:30;oscar:verse:57:53:49:47:26:7:47;oscar:bridge:80:66:68:64:37:14:64;papa:verse:51:51:37:43:34:5:43;papa:bridge:74:64:56:60:45:12:60;papa:drop:27:77:75:77:56:19:38";
 c.tags={"club","eval-only"};
 profiles_={a,b,c};
 Profile tt=a;tt.id="tpl-adam";tt.name="Adam training";templates_.push_back(tt);
 tt=b;tt.id="tpl-early-stop";tt.name="Early-stop training";templates_.push_back(tt);
 tt=c;tt.id="tpl-eval-only";tt.name="Eval-only training";templates_.push_back(tt);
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
  auto delta=[&](int&field,int lo,int hi){int old=field;
      int v=std::clamp(field+num,lo,hi);field=v;
      ok=v!=old&&validate(*q);if(!ok)field=old;};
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
  else if(op=="samplecap")delta(q->sample_cap,8,512);
  else if(op=="memorykb"){int old=q->memory_kb;
      int v=snap_memory(old,num);q->memory_kb=v;
      ok=v!=old&&validate(*q);if(!ok)q->memory_kb=old;}
  else if(op=="deadline")delta(q->deadline_ms,0,30000);
  else if(op=="workers")delta(q->workers,1,16);
  else if(op=="labelcap")delta(q->label_cap,0,7);
  else if(op=="groupcap"){int old=q->group_cap;int v=old;for(int k=0;k<num;k++)v*=2;for(int k=0;k<-num;k++)v/=2;v=std::clamp(v,1,64);q->group_cap=v;ok=v!=old&&validate(*q);if(!ok)q->group_cap=old;}
  else if(op=="epochbudget")delta(q->epoch_budget,1,60);
  else if(op=="sources")delta(q->source_count,0,8);
  else if(op=="noise")delta(q->noise_pct,0,80);
  else if(op=="shift")delta(q->shift_pct,0,100);
  else if(op=="seed")delta(q->seed,0,99999);
  else if(op=="confidence")delta(q->confidence_pct,0,100);
  else if(op=="mode"){Profile cand=*q;cand.mode=std::string(arg);
      ok=mode_ok_fn(arg)&&q->mode!=arg&&validate(cand);
      if(ok)q->mode=std::string(arg);}
  else if(op=="policy"){Profile cand=*q;cand.policy=std::string(arg);
      ok=policy_ok(arg)&&q->policy!=arg&&validate(cand);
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
  if(!needle.empty()&&!has(x.id,needle)&&!has(x.name,needle)
     &&!has(x.mode,needle)&&!has(x.policy,needle)
     &&!has(tags_str(x),needle)&&!has(x.note,needle)
     &&!has(x.stream,needle))continue;
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].sample_cap;break;case 2:k=st.sample_count;break;
    case 3:k=st.score;break;case 4:k=o[i].memory_kb;break;
    case 5:k=st.est_train_us;break;default:k=0;}
   keys.emplace_back(k,i);}
  std::sort(keys.begin(),keys.end(),[&](auto&a,auto&b){
   return desc?a.first>b.first:a.first<b.first;});
  std::vector<Profile> sorted;sorted.reserve(o.size());
  for(auto&k:keys)sorted.push_back(std::move(o[k.second]));
  o=std::move(sorted);}
 else if(desc)std::reverse(o.begin(),o.end());
 return o;}
std::vector<std::string> Registry::diagnostics()const{std::vector<std::string>o;
 std::set<std::string> names;std::set<std::string> combos;
 for(auto&x:profiles_){auto s=stats(x);
  if(s.provenance_blocked)o.push_back(x.id+": provenance dataset non dichiarata (intent bloccato)");
  if(s.awaiting_dataset)o.push_back(x.id+": nessun dataset dichiarato (awaiting-dataset)");
  if(s.degraded)o.push_back(x.id+": training degradato (parse/label/caps/memory/underfit)");
  if(s.label_errors>0)o.push_back(x.id+": campioni duplicati o label in conflitto");
  if(x.memory_kb>8192)o.push_back(x.id+": memory cap >8192KB (dataset pesante)");
  if(s.underfit&&x.mode!="eval-only")o.push_back(x.id+": underfit (MAE held-out sopra baseline o train <4)");
  if(x.stream.empty())o.push_back(x.id+": stream campioni vuoto");
  if(s.sample_count==0&&x.mode!="eval-only")o.push_back(x.id+": nessun campione dichiarato per il mode");
  if(s.test_count==0&&s.sample_count>0)o.push_back(x.id+": nessuno split test (creator insufficienti o seed)");
  if(s.val_count==0&&s.sample_count>0)o.push_back(x.id+": nessuno split val (early-stop senza val)");
  if(s.est_train_us>10000)o.push_back(x.id+": training stimato >10ms (dichiarato, non misurato)");
  if(s.budget_pct>80)o.push_back(x.id+": memory cap usato >80%");
  if(x.shift_pct>85)o.push_back(x.id+": shift dichiarato >85%");
  if(x.source_count==0)o.push_back(x.id+": nessuna sorgente dataset dichiarata");
  if(x.confidence_pct<50)o.push_back(x.id+": confidenza <50% (stage bloccato)");
  if(!s.safety_ok)o.push_back(x.id+": safety gate training non verificato");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");
  if(!combos.insert(x.mode+"/"+x.policy+"/"+std::to_string(x.sample_cap)).second)
   o.push_back(x.id+": combo mode/policy/sample-cap duplicata nel registry");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::string o;
 o.reserve(128+profiles_.size()*160);
 if(fmt==1)o+="id,name,mode,policy,sample_cap,memory_kb,deadline_ms,workers,label_cap,group_cap,state,active,sample_count,degraded,awaiting_dataset,mode_ok,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o+="| id | name | mode | sample_cap | state | grade |\n|---|---|---|---|---|---|\n";
 else o+="TRAINDEPTH REPORT (registry, intent only, split per creator + training lineare deterministico reale su campioni dichiarati, hash riproducibilita, no output, TX OFF)\n";
 for(auto&x:profiles_){auto st=stats(x);
  if(fmt==1){o+=x.id;o+=',';o+=x.name;o+=',';o+=x.mode;o+=',';
   o+=x.policy;
   auto num=[&](int v){o+=',';o+=std::to_string(v);};
   num(x.sample_cap);num(x.memory_kb);num(x.deadline_ms);num(x.workers);
   num(x.label_cap);num(x.group_cap);
   o+=',';o+=st.state;o+=',';o+=st.active;
   num(st.sample_count);num(st.degraded?1:0);num(st.awaiting_dataset?1:0);
   num(st.mode_ok?1:0);num(st.score);
   o+=',';o+=st.grade;num(x.locked?1:0);num(x.favorite?1:0);
   o+=',';o+=tags_str(x);o+='\n';}
  else if(fmt==2){o+="| ";o+=x.id;o+=" | ";o+=x.name;o+=" | ";o+=x.mode;
   o+=" | ";o+=std::to_string(x.sample_cap);o+=" | ";o+=st.state;
   o+=" | ";o+=st.grade;o+=" |\n";}
  else{o+=x.id;o+=' ';o+=x.name;o+=" mode=";o+=x.mode;
   o+=" policy=";o+=x.policy;
   o+=" samplecap=";o+=std::to_string(x.sample_cap);
   o+=" memorykb=";o+=std::to_string(x.memory_kb);
   o+=" deadline=";o+=std::to_string(x.deadline_ms);
   o+=" workers=";o+=std::to_string(x.workers);
   o+=" labelcap=";o+=std::to_string(x.label_cap);
   o+=" groupcap=";o+=std::to_string(x.group_cap);
   o+=" state=";o+=st.state;o+=" active=";o+=st.active;
   o+=" sample_count=";o+=std::to_string(st.sample_count);
   o+=" degraded=";o+=std::to_string(st.degraded?1:0);
   o+=" awaitingDataset=";o+=std::to_string(st.awaiting_dataset?1:0);
   o+=" modeOk=";o+=std::to_string(st.mode_ok?1:0);
   o+=" mae=";o+=std::to_string(st.mae_x1000);
   o+=" baselineMae=";o+=std::to_string(st.baseline_mae_x1000);
   o+=" reproHash=";o+=st.repro_hash;
   o+=" score=";o+=std::to_string(st.score);o+=st.grade;
   if(x.locked)o+=" locked";
   if(st.provenance_blocked)o+=" PROVENANCE-BLOCKED";
   o+='\n';}}
 return o;}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-TRAINDEPTH-2\n";
 o<<"safety txOff=1 intentOnly=1 registryOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-TRAINDEPTH-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split_sv(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-TRAINDEPTH-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-TRAINDEPTH-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-TRAINDEPTH-2"))
  return fail(e,"header codec non riconosciuto");
 i++;Registry tmp;tmp.profiles_.clear();tmp.templates_.clear();tmp.saved_.clear();
 for(;i<lines.size();i++){auto&t=lines[i];
  if(t.empty()||t=="end")continue;
  auto tok=split_sv(t,' ');
  if(tok[0]=="safety")continue;
  if(tok[0]=="profile"||tok[0]=="template"){Profile x;
   if(!parse_line(tok,x,v1)||!validate(x,e))return fail(e,"riga profilo non valida");
   (tok[0]=="profile"?tmp.profiles_:tmp.templates_).push_back(std::move(x));}
  else if(tok[0]=="saved"&&tok.size()>=3)tmp.saved_.emplace_back(unesc(tok[1]),unesc(tok[2]));
  else if(tok[0]=="teach-excluded"&&tok.size()>=2)tmp.teach_excluded_.push_back(unesc(tok[1]));
  else return fail(e,"riga codec sconosciuta");}
 std::set<std::string> ids;for(auto&x:tmp.profiles_)if(!ids.insert(x.id).second)
  return fail(e,"id duplicati nel codec");
 profiles_=std::move(tmp.profiles_);templates_=std::move(tmp.templates_);
 saved_=std::move(tmp.saved_);
 teach_excluded_=std::move(tmp.teach_excluded_);
 staged_.clear();log("decode");return true;}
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
  <<" registryOnly=1 txOff=1";
 for(auto&x:profiles_){auto s=stats(x);
  o<<"\n"<<x.id<<" mode "<<x.mode<<" samplecap="<<x.sample_cap
   <<" state "<<s.state<<" policy "<<s.active
   <<" sample_count "<<s.sample_count<<" mae "<<s.mae_x1000
   <<" baseline "<<s.baseline_mae_x1000<<" repro "<<s.repro_hash
   <<" degraded "<<(s.degraded?1:0)
   <<" grade "<<s.grade<<(s.provenance_blocked?" provenance_blocked":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*mode,*policy;int sample_cap,memory,deadline,workers,grp,epoch;};
 static const Base bases[]={
  {"concert","adam","reproducible",128,2048,12000,4,16,30},
  {"theatre","early-stop","strict-provenance",128,1024,8000,2,8,40},
  {"club","eval-only","locked-down",64,256,0,1,4,5},
  {"broadcast","adam","reproducible",256,4096,15000,4,16,40},
  {"corporate","sgd","strict-provenance",128,1024,8000,2,8,30},
  {"worship","adam","reproducible",128,2048,12000,4,16,30},
  {"festival","early-stop","explore",256,4096,15000,4,16,40},
  {"custom","adam","reproducible",128,2048,12000,4,16,30}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" training";x.mode=bs->mode;
  x.policy=bs->policy;x.sample_cap=bs->sample_cap;
  x.memory_kb=bs->memory;
  x.epoch_budget=bs->epoch;x.source_count=5;x.group_cap=bs->grp;
  x.deadline_ms=bs->deadline==0?0:std::clamp(bs->deadline+(variant%3)*1000,0,30000);
  x.workers=bs->workers;x.seed=7+variant;
  x.shift_pct=std::clamp(25+energy/2,0,100);
  x.confidence_pct=std::clamp(50+energy/3,0,100);
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  const char* creators[]={"alpha","bravo","charlie","delta","echo","foxtrot","golf","hotel"};
  const char* secs[]={"chorus","verse","bridge","drop","intro","outro"};
  x.stream.clear();
  for(int i=0;i<8;i++)for(int j=0;j<3;j++){
   int e=25+((i*17+j*23+variant*3)%70),w=40+((i*11+j*13)%55);
   int s2=30+((i*7+j*19)%60),in=30+((i*13+j*17)%65);
   int mo=15+((i*19+j*11)%75),sb=(i*5+j*7)%40;
   int tgt=int(std::clamp(std::lround(0.55*e+0.25*in+0.10*w-0.20*sb),0L,100L));
   if(!x.stream.empty())x.stream+=';';
   x.stream+=std::string(creators[i])+":"+secs[(i+j)%6]+":"
    +std::to_string(e)+":"+std::to_string(w)+":"+std::to_string(s2)+":"
    +std::to_string(in)+":"+std::to_string(mo)+":"+std::to_string(sb)
    +":"+std::to_string(tgt);}
  if(x.mode=="eval-only")x.stream=x.stream.substr(0,x.stream.find(';',x.stream.find(';')+1));
  x.train_flag=x.mode=="eval-only"?0:1;
  x.note="proposta AI deterministica, campioni dichiarati/sintetici da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&tg:x.tags)if(std::find(q.tags.begin(),q.tags.end(),tg)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(s.provenance_blocked)score-=40;
  if(s.awaiting_dataset)score-=40;
  if(s.degraded)score-=15;
  if(!s.safety_ok)score-=30;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "mode/policy scopo + tag preferiti + fit MAE held-out/training stimato"};have=true;}}
  if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.provenance_blocked?" provenance_blocked":"")
  <<" mode "<<p.profile.mode<<" samplecap="<<p.profile.sample_cap
  <<" state "<<s.state<<" policy "<<s.active
  <<" sample_count "<<s.sample_count<<" mae "<<s.mae_x1000
   <<" baseline "<<s.baseline_mae_x1000<<" repro "<<s.repro_hash
   <<" degraded "<<(s.degraded?1:0)
  <<" mode_ok "<<(s.mode_ok?1:0)
  <<" grade "<<s.grade<<" score "<<p.score
  <<" registryOnly=1 txOff=1";return o.str();}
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
  <<" envelope=workers 1..16, memory budget set dichiarato, deadline 0..30000ms, "
    "split per creator senza leak + training lineare deterministico (SGD/Adam/early-stop) con MAE held-out vs baseline e hash riproducibilita, "
    "registry only (campioni dichiarati/sintetici, non e il modello Director, pesi mai applicati a Director/ShowEngine, cap sicurezza mai allentati), "
    "intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(s.provenance_blocked)return fail(e,"provenance dataset non dichiarata: intent rifiutato");
 if(s.awaiting_dataset)return fail(e,"nessun dataset dichiarato: intent rifiutato");
 if(s.est_train_us>10000)return fail(e,"training stimato >10ms (dichiarato, non misurato): intent rifiutato, correggi profilo");
 if(q->confidence_pct<50)return fail(e,"confidenza <50%: intent rifiutato");
 if(q->mode=="eval-only"||s.underfit)return fail(e,"mode eval-only/underfit: stage intent training rifiutato");
 if(s.label_errors>0)return fail(e,"campioni duplicati o label in conflitto: intent rifiutato");
 if(!s.safety_ok)return fail(e,"safety gate training non verificato: intent rifiutato");
 staged_=std::string(id);log("stage-intent");return true;}
bool Registry::request_output(bool on,std::string*e)const{
 if(on)return fail(e,"output bloccato: demo mode, TX OFF (interlock)");
 return true;}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{
 auto rows=search(text,sort_idx,desc,tag,fav,locked);
 std::string o;o.reserve(256+rows.size()*760);
 auto num=[&](long long v){o+=std::to_string(v);};
 auto str=[&](std::string_view v){o+='"';jesc_into(o,v);o+='"';};
 auto boolean=[&](bool v){o+=v?"true":"false";};
 o+="{\"txOff\":true,\"registryOnly\":true,\"count\":";
 num((long long)profiles_.size());o+=",\"shown\":";
 num((long long)rows.size());o+=",\"staged\":";str(staged_);
 o+=",\"profilesReturned\":";num((long long)std::min<size_t>(rows.size(),64));o+=",\"profiles\":[";
 size_t rcap=std::min<size_t>(rows.size(),64);
 for(size_t i=0;i<rcap;i++){auto&x=rows[i];auto st=stats(x);
  if(i)o+=',';
  o+="{\"id\":";str(x.id);o+=",\"name\":";str(x.name);
  o+=",\"kind\":";str(x.mode);o+=",\"mode\":";str(x.mode);
  o+=",\"policy\":";str(x.policy);
  o+=",\"sample_cap\":";num(x.sample_cap);
  o+=",\"memoryKb\":";num(x.memory_kb);
  o+=",\"deadlineMs\":";num(x.deadline_ms);
  o+=",\"workers\":";num(x.workers);
  o+=",\"label_cap\":";num(x.label_cap);
  o+=",\"groupCap\":";num(x.group_cap);
  o+=",\"epochBudget\":";num(x.epoch_budget);
  o+=",\"source_count\":";num(x.source_count);
  o+=",\"noisePct\":";num(x.noise_pct);
  o+=",\"shiftPct\":";num(x.shift_pct);
  o+=",\"confidencePct\":";num(x.confidence_pct);
  o+=",\"provenanceFlag\":";num(x.provenance_flag);
  o+=",\"datasetPresent\":";num(x.dataset_present);
  o+=",\"trainFlag\":";num(x.train_flag);
  o+=",\"seed\":";num(x.seed);
  o+=",\"outputEnabled\":";num(x.output_enabled);
  o+=",\"locked\":";boolean(x.locked);
  o+=",\"favorite\":";boolean(x.favorite);
  o+=",\"note\":";str(x.note);o+=",\"stream\":";str(x.stream);
  o+=",\"tags\":[";
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';str(x.tags[k]);}
  o+="],\"valid\":";boolean(st.valid);
  o+=",\"state\":";str(st.state);o+=",\"active\":";str(st.active);
  o+=",\"code\":";str(st.code);
  o+=",\"sample_count\":";num(st.sample_count);
  o+=",\"degraded\":";boolean(st.degraded);
  o+=",\"awaitingDataset\":";boolean(st.awaiting_dataset);
  o+=",\"provenanceBlocked\":";boolean(st.provenance_blocked);
  o+=",\"modeOk\":";boolean(st.mode_ok);
  o+=",\"safetyOk\":";boolean(st.safety_ok);
  o+=",\"memoryUsedKb\":";num(st.memory_used_kb);
  o+=",\"budgetPct\":";num(st.budget_pct);
  o+=",\"loadPct\":";num(st.load_pct);
  o+=",\"estTrainUs\":";num(st.est_train_us);
  o+=",\"streamBytes\":";num(st.stream_bytes);
  o+=",\"trainCount\":";num(st.train_count);
  o+=",\"epochsRun\":";num(st.epochs_run);
  o+=",\"uniqueGroups\":";num(st.unique_groups);
  o+=",\"testCount\":";num(st.test_count);
  o+=",\"valCount\":";num(st.val_count);
  o+=",\"labelErrors\":";num(st.label_errors);
  o+=",\"splitState\":";str(st.split_state);
  o+=",\"reproHash\":";str(st.repro_hash);
  o+=",\"maeX1000\":";num(st.mae_x1000);
  o+=",\"baselineMaeX1000\":";num(st.baseline_mae_x1000);
  o+=",\"earlyStopped\":";boolean(st.early_stopped);
  o+=",\"reproState\":";str(st.repro_state);
  o+=",\"underfit\":";boolean(st.underfit);
  o+=",\"lossX1000\":";num(st.loss_x1000);
  o+=",\"weightNormX100\":";num(st.weight_norm_x100);
  o+=",\"accuracyPct\":";num(st.accuracy_pct);
  o+=",\"warnings\":";num(st.warnings);
  o+=",\"score\":";num(st.score);
  o+=",\"grade\":";str(st.grade);o+='}';}
 o+="],\"templates\":[";
 for(size_t i=0;i<templates_.size();i++){if(i)o+=',';
  o+="{\"id\":";str(templates_[i].id);
  o+=",\"name\":";str(templates_[i].name);o+='}';}
 o+="],\"savedSearches\":[";
 for(size_t i=0;i<saved_.size();i++){if(i)o+=',';str(saved_[i].first);}
 auto d=diagnostics();
 o+="],\"diagnosticsTotal\":";num((long long)d.size());
 o+=",\"diagnostics\":[";
 size_t dcap=std::min<size_t>(d.size(),32);
 for(size_t i=0;i<dcap;i++){if(i)o+=',';str(d[i]);}
 o+="],\"audit\":[";
 size_t start=audit_.size()>8?audit_.size()-8:0;
 for(size_t i=start;i<audit_.size();i++){if(i>start)o+=',';str(audit_[i]);}
 o+="]}";return o;}
} // namespace lumen::traindepth

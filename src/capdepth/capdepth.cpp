#include "lumen/capdepth/capdepth.hpp"
#include "lumen/captureback/captureback.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::capdepth {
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
bool backend_ok(std::string_view k){return captureback::parse_backend(k).has_value();}
bool format_ok(std::string_view k){return captureback::parse_sample_format(k).has_value();}
const int kRates[]={8000,16000,22050,44100,48000,88200,96000,176400,192000};
bool rate_ok(int r){for(int v:kRates)if(v==r)return true;return false;}
int snap_rate(int r,int steps){int i=4;for(int k=0;k<9;k++)if(kRates[k]==r)i=k;
 return kRates[std::clamp(i+steps,0,8)];}
// Declared model capabilities per backend (registry model, not a
// device query): negotiation preference falls back inside these.
captureback::CaptureCapabilities caps_of(std::string_view b){
 using captureback::SampleFormat;
 captureback::CaptureCapabilities c;
 if(b=="asio"){c.sample_rates={44100,48000,88200,96000,176400,192000};
  c.channel_counts={1,2,4,8,16,32,64};
  c.sample_formats={SampleFormat::S16,SampleFormat::S24,SampleFormat::S32,
                    SampleFormat::F32,SampleFormat::F64};}
 else if(b=="coreaudio"){c.sample_rates={44100,48000,88200,96000,176400,192000};
  c.channel_counts={1,2,4,6,8,16,32,64};
  c.sample_formats={SampleFormat::S16,SampleFormat::S24,SampleFormat::S32,
                    SampleFormat::F32,SampleFormat::F64};}
 else if(b=="alsa"){c.sample_rates={8000,16000,22050,44100,48000,88200,96000,192000};
  c.channel_counts={1,2,4,6,8,16,32};
  c.sample_formats={SampleFormat::U8,SampleFormat::S16,SampleFormat::S24,
                    SampleFormat::S32,SampleFormat::F32};}
 else{c.sample_rates={44100,48000,88200,96000,192000};
  c.channel_counts={1,2,4,6,8,16,32};
  c.sample_formats={SampleFormat::S16,SampleFormat::S24,SampleFormat::S32,
                    SampleFormat::F32};}
 return c;}
std::string line_of(const Profile&x){std::ostringstream o;
 o<<"profile "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.backend)<<' '<<esc(x.format)
  <<' '<<x.channels<<' '<<x.sample_rate<<' '<<x.buffer_frames<<' '<<x.periods
  <<' '<<x.gain_db_x10<<' '<<x.retry_max<<' '<<x.retry_delay_ms
  <<' '<<x.retry_max_delay_ms<<' '<<x.xrun_budget_pct<<' '<<x.cpu_pct
  <<' '<<x.level_pct<<' '<<x.permission_flag<<' '<<x.device_present
  <<' '<<x.exclusive_flag<<' '<<x.output_enabled
  <<' '<<(x.locked?1:0)<<' '<<(x.favorite?1:0)
  <<' '<<esc(tags_str(x))<<' '<<esc(x.note);return o.str();}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:23u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.backend=unesc(t[i++]);
 if(v1){x.channels=std::stoi(t[i++]);x.sample_rate=std::stoi(t[i++]);
  x.buffer_frames=std::stoi(t[i++]);x.periods=std::stoi(t[i++]);return true;}
 x.format=unesc(t[i++]);x.channels=std::stoi(t[i++]);
 x.sample_rate=std::stoi(t[i++]);x.buffer_frames=std::stoi(t[i++]);
 x.periods=std::stoi(t[i++]);x.gain_db_x10=std::stoi(t[i++]);
 x.retry_max=std::stoi(t[i++]);x.retry_delay_ms=std::stoi(t[i++]);
 x.retry_max_delay_ms=std::stoi(t[i++]);x.xrun_budget_pct=std::stoi(t[i++]);
 x.cpu_pct=std::stoi(t[i++]);x.level_pct=std::stoi(t[i++]);
 x.permission_flag=std::stoi(t[i++]);x.device_present=std::stoi(t[i++]);
 x.exclusive_flag=std::stoi(t[i++]);x.output_enabled=std::stoi(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.backend+"|"+x.format
 +"|"+std::to_string(x.channels)+"|"+std::to_string(x.sample_rate)
 +"|"+std::to_string(x.buffer_frames)+"|"+std::to_string(x.periods)
 +"|"+std::to_string(x.exclusive_flag);}
} // namespace
Stats stats(const Profile&x){
 static std::unordered_map<std::string,Stats> cache;
 std::string key=x.backend+"|"+x.format+"|"+std::to_string(x.channels)
  +"|"+std::to_string(x.sample_rate)+"|"+std::to_string(x.buffer_frames)
  +"|"+std::to_string(x.periods)+"|"+std::to_string(x.gain_db_x10)
  +"|"+std::to_string(x.retry_max)+"|"+std::to_string(x.retry_delay_ms)
  +"|"+std::to_string(x.retry_max_delay_ms)+"|"+std::to_string(x.xrun_budget_pct)
  +"|"+std::to_string(x.cpu_pct)+"|"+std::to_string(x.level_pct)
  +"|"+std::to_string(x.permission_flag)+"|"+std::to_string(x.device_present)
  +"|"+std::to_string(x.exclusive_flag)+"|"+std::to_string(x.output_enabled);
 auto hit=cache.find(key);if(hit!=cache.end())return hit->second;
 Stats s;
 // Deterministic capture model: preference negotiation against
 // declared backend capabilities (captureback::negotiate), stream
 // machine drill (configure/start/run/stop + failure/recover),
 // recovery policy delays and backend-config codec round-trip.
 // No device opened or queried; simulated presence/permission/cpu.
 bool has_device=x.device_present!=0;
 s.awaiting_device=!has_device;
 s.permission_denied=(x.permission_flag==0);
 auto backend=captureback::parse_backend(x.backend);
 auto format=captureback::parse_sample_format(x.format);
 captureback::CaptureRequest req;
 req.sample_rates={std::uint32_t(std::max(0,x.sample_rate)),48000,44100};
 req.channel_counts={std::uint16_t(std::clamp(x.channels,0,65535)),2,1};
 if(format)req.sample_formats={*format,captureback::SampleFormat::F32,
                               captureback::SampleFormat::S16};
 auto neg=captureback::negotiate(req,caps_of(x.backend));
 bool negotiated=neg.selected.has_value();
 if(negotiated){s.negotiated_rate=int(neg.selected->sample_rate);
  s.negotiated_channels=int(neg.selected->channels);
  s.active=std::string(captureback::sample_format_key(neg.selected->sample_format));
  s.fallback=s.negotiated_rate!=x.sample_rate
    ||s.negotiated_channels!=x.channels||s.active!=x.format;}
 else s.active="none";
 // Stream drill: full lifecycle must be accepted; failure from
 // running must recover to ready (configured), never resurrect TX.
 captureback::StreamMachine sm;bool drill=true;
 using captureback::StreamEvent;
 drill&=sm.apply(StreamEvent::Configure).accepted;
 drill&=sm.apply(StreamEvent::Start).accepted;
 drill&=sm.apply(StreamEvent::StartSucceeded).accepted;
 bool running=sm.state()==captureback::StreamState::Running;
 drill&=sm.apply(StreamEvent::Failure).accepted;
 drill&=sm.apply(StreamEvent::Recover).accepted;
 drill&=sm.state()==captureback::StreamState::Ready;
 drill&=sm.apply(StreamEvent::Start).accepted;
 drill&=sm.apply(StreamEvent::StartSucceeded).accepted;
 drill&=sm.apply(StreamEvent::Stop).accepted;
 drill&=sm.apply(StreamEvent::StopSucceeded).accepted;
 drill&=sm.apply(StreamEvent::Close).accepted;
 s.stream_ok=drill&&running;
 // Recovery policy: transient retry delay (exponential, capped),
 // device-unavailable waits, permission stops (captureback rules).
 captureback::RecoveryPolicy pol;
 pol.max_retries=std::uint32_t(std::max(0,x.retry_max));
 pol.initial_delay_ms=std::uint32_t(std::max(0,x.retry_delay_ms));
 pol.max_delay_ms=std::uint32_t(std::max(0,x.retry_max_delay_ms));
 auto rec=captureback::recovery_for(pol,captureback::CaptureError::Transient,1);
 s.recovery_delay_ms=int(rec.delay_ms);
 bool recovery_ok=
   captureback::recovery_for(pol,captureback::CaptureError::DeviceUnavailable,1).action
     ==captureback::RecoveryAction::WaitForDevice
   &&captureback::recovery_for(pol,captureback::CaptureError::PermissionDenied,1).action
     ==captureback::RecoveryAction::Stop;
 // Backend-config codec round-trip on the negotiated format.
 bool codec_ok=false;
 if(backend&&negotiated){captureback::BackendConfig cfg;
  cfg.backend=*backend;cfg.format=*neg.selected;
  cfg.exclusive=x.exclusive_flag!=0;
  cfg.buffer_frames=std::uint32_t(std::max(0,x.buffer_frames));
  auto enc=captureback::encode_backend_config(cfg);
  auto dec=enc?captureback::decode_backend_config(enc.text)
              :captureback::ConfigDecodeResult{};
  codec_ok=dec.config.has_value()&&*dec.config==cfg;}
 int rate=s.negotiated_rate>0?s.negotiated_rate:48000;
 s.latency_us=int(std::lround(double(x.buffer_frames)*x.periods*1000000.0/rate));
 s.callbacks=has_device&&!s.permission_denied?x.periods:0;
 // Xrun risk model: small buffer + high simulated cpu + many
 // channels; level after gain, clipped at 100 (warning, not applied).
 double risk=0;
 if(x.buffer_frames<128)risk+=18;else if(x.buffer_frames<256)risk+=8;
 if(x.cpu_pct>85)risk+=20;else if(x.cpu_pct>70)risk+=10;else if(x.cpu_pct>55)risk+=4;
 if(x.channels>16)risk+=8;else if(x.channels>8)risk+=4;
 if(s.fallback)risk+=5;
 s.xruns_est=int(std::clamp(std::lround(risk),0L,100L));
 s.level_out_pct=int(std::clamp(std::lround(
   x.level_pct*std::pow(10.0,x.gain_db_x10/200.0)),0L,100L));
 s.cpu_out_pct=std::clamp(x.cpu_pct+(x.channels>8?5:0)+(x.buffer_frames<128?5:0),0,100);
 s.channels_ready=s.awaiting_device||s.permission_denied?0:s.negotiated_channels;
 s.safety_ok=negotiated&&s.stream_ok&&recovery_ok&&codec_ok
   &&x.output_enabled==0;
 s.state=s.permission_denied?"permission-denied"
   :s.awaiting_device?"awaiting-device"
   :s.fallback?"fallback":"running";
 s.code=s.awaiting_device?"no-device"
   :s.permission_denied?"no-permission"
   :s.fallback?"negotiation-fallback":"model-only";
 s.warnings=0;
 if(s.fallback)s.warnings++;
 if(x.buffer_frames<128)s.warnings++;
 if(s.latency_us>50000)s.warnings++;
 if(s.level_out_pct>=100)s.warnings++;
 if(x.cpu_pct>85)s.warnings++;
 if(x.retry_max==0)s.warnings++;
 if(s.xruns_est>x.xrun_budget_pct)s.warnings++;
 s.valid=!s.awaiting_device&&!s.permission_denied&&negotiated&&s.stream_ok;
 double sc=100;
 if(s.permission_denied)sc-=55;
 if(s.awaiting_device)sc-=45;
 if(s.fallback)sc-=12;
 if(s.xruns_est>x.xrun_budget_pct)sc-=12;
 if(s.latency_us>50000)sc-=10;else if(s.latency_us>20000)sc-=5;
 if(x.buffer_frames<128)sc-=8;
 if(s.level_out_pct>=100)sc-=10;
 if(x.cpu_pct>85)sc-=10;else if(x.cpu_pct>70)sc-=5;
 if(x.retry_max==0)sc-=6;
 if(!s.safety_ok)sc-=25;
 sc-=std::min(15,s.warnings*3);
 s.score=int(std::clamp(std::lround(sc),0L,100L));
 s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,s);return s;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!backend_ok(x.backend))return fail(e,"backend sconosciuto (wasapi/asio/coreaudio/alsa)");
 if(!format_ok(x.format))return fail(e,"formato sconosciuto (u8/s16/s24/s32/f32/f64)");
 if(x.channels<1||x.channels>64)return fail(e,"canali fuori range 1..64");
 if(!rate_ok(x.sample_rate))return fail(e,"sample rate fuori set dichiarato (8000..192000)");
 if(x.buffer_frames<16||x.buffer_frames>8192)return fail(e,"buffer fuori range 16..8192 frame");
 if(x.periods<2||x.periods>8)return fail(e,"periodi fuori range 2..8");
 if(x.gain_db_x10<-600||x.gain_db_x10>600)return fail(e,"gain fuori range -60..+60 dB");
 if(x.retry_max<0||x.retry_max>10)return fail(e,"retry fuori range 0..10");
 if(x.retry_delay_ms<0||x.retry_delay_ms>5000)return fail(e,"retry delay fuori range 0..5000ms");
 if(x.retry_max_delay_ms<0||x.retry_max_delay_ms>30000
    ||x.retry_max_delay_ms<x.retry_delay_ms)
  return fail(e,"retry max delay fuori range o < delay iniziale");
 if(x.xrun_budget_pct<0||x.xrun_budget_pct>100)return fail(e,"xrun budget fuori range 0..100");
 if(x.cpu_pct<0||x.cpu_pct>100)return fail(e,"cpu simulata fuori range 0..100");
 if(x.level_pct<0||x.level_pct>100)return fail(e,"livello simulato fuori range 0..100");
 if((x.permission_flag!=0&&x.permission_flag!=1)
    ||(x.device_present!=0&&x.device_present!=1)
    ||(x.exclusive_flag!=0&&x.exclusive_flag!=1))
  return fail(e,"flag permission/device/exclusive devono essere 0|1");
 if(x.exclusive_flag==1&&x.backend!="wasapi"&&x.backend!="asio")
  return fail(e,"exclusive: solo wasapi/asio nel modello registry");
 if(x.format=="u8"&&x.backend!="alsa")
  return fail(e,"u8: solo alsa nel modello registry");
 if(x.format=="f64"&&x.backend!="asio"&&x.backend!="coreaudio")
  return fail(e,"f64: solo asio/coreaudio nel modello registry");
 if(x.output_enabled!=0)
  return fail(e,"output_enabled deve restare 0 (TX OFF interlock)");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="cap-wasapi-concert";a.name="Concerto WASAPI";
 a.backend="wasapi";a.format="f32";a.channels=8;a.sample_rate=48000;
 a.buffer_frames=256;a.periods=4;a.cpu_pct=45;a.level_pct=60;
 a.favorite=true;a.tags={"concert","wasapi"};
 a.note="seed etichettato demo, device simulato model only";
 Profile b;b.id="cap-coreaudio-theatre";b.name="Teatro CoreAudio";
 b.backend="coreaudio";b.format="s24";b.channels=2;b.sample_rate=48000;
 b.buffer_frames=512;b.periods=4;b.cpu_pct=30;b.level_pct=45;
 b.tags={"theatre","coreaudio"};
 Profile c;c.id="cap-alsa-club";c.name="Club ALSA";
 c.backend="alsa";c.format="s32";c.channels=16;c.sample_rate=48000;
 c.buffer_frames=128;c.periods=3;c.cpu_pct=65;c.level_pct=75;
 c.tags={"club","alsa"};
 profiles_={a,b,c};
 Profile tt=a;tt.id="tpl-concert";tt.name="Concert capture";templates_.push_back(tt);
 tt=b;tt.id="tpl-theatre";tt.name="Theatre capture";templates_.push_back(tt);
 tt=c;tt.id="tpl-club";tt.name="Club capture";templates_.push_back(tt);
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
  else if(op=="channels")delta(q->channels,1,64);
  else if(op=="rate"){int v=snap_rate(q->sample_rate,num);
      ok=v!=q->sample_rate;q->sample_rate=v;}
  else if(op=="buffer")delta(q->buffer_frames,16,8192);
  else if(op=="periods")delta(q->periods,2,8);
  else if(op=="gain")delta(q->gain_db_x10,-600,600);
  else if(op=="retry")delta(q->retry_max,0,10);
  else if(op=="delay"){delta(q->retry_delay_ms,0,5000);
      if(q->retry_max_delay_ms<q->retry_delay_ms)
       q->retry_max_delay_ms=q->retry_delay_ms;}
  else if(op=="maxdelay")delta(q->retry_max_delay_ms,q->retry_delay_ms,30000);
  else if(op=="xrunbudget")delta(q->xrun_budget_pct,0,100);
  else if(op=="cpu")delta(q->cpu_pct,0,100);
  else if(op=="level")delta(q->level_pct,0,100);
  else if(op=="backend"){Profile cand=*q;cand.backend=std::string(arg);
      ok=backend_ok(arg)&&q->backend!=arg&&validate(cand);
      if(ok)q->backend=std::string(arg);}
  else if(op=="format"){Profile cand=*q;cand.format=std::string(arg);
      ok=format_ok(arg)&&q->format!=arg&&validate(cand);
      if(ok)q->format=std::string(arg);}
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
   std::string hay=lower(x.id+" "+x.name+" "+x.backend+" "+x.format+" "
                         +tags_str(x)+" "+x.note);
   if(hay.find(needle)==std::string::npos)continue;}
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].channels;break;case 2:k=st.channels_ready;break;
    case 3:k=st.score;break;case 4:k=o[i].sample_rate;break;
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
  if(s.permission_denied)o.push_back(x.id+": permesso microfono simulato negato");
  if(s.awaiting_device)o.push_back(x.id+": nessun device simulato (awaiting-device)");
  if(s.fallback)o.push_back(x.id+": negoziazione fallback rate/canali/formato");
  if(x.buffer_frames<128)o.push_back(x.id+": buffer <128 frame (rischio xrun)");
  if(s.latency_us>50000)o.push_back(x.id+": latenza capture simulata >50ms");
  if(s.level_out_pct>=100)o.push_back(x.id+": livello dopo gain in clipping simulato");
  if(x.cpu_pct>85)o.push_back(x.id+": cpu simulata >85%");
  if(x.retry_max==0)o.push_back(x.id+": nessun retry recovery");
  if(s.xruns_est>x.xrun_budget_pct)o.push_back(x.id+": rischio xrun sopra budget");
  if(!s.safety_ok)o.push_back(x.id+": drill captureback non verificato");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");
  if(!combos.insert(x.backend+"/"+x.format+"/"+std::to_string(x.channels)).second)
   o.push_back(x.id+": combo backend/formato/canali duplicata nel registry");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,backend,format,channels,sample_rate,buffer_frames,periods,gain_db_x10,retry_max,state,active,channels_ready,fallback,awaiting_device,stream_ok,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | backend | channels | state | grade |\n|---|---|---|---|---|---|\n";
 else o<<"CAPDEPTH REPORT (registry, intent only, simulated device, "
         "model only, TX OFF)\n";
 for(auto&x:profiles_){auto s=stats(x);char buf[1024];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%s,%d,%d,%d,%d,%d,%d,%s,%s,%d,%d,%d,%d,%d,%s,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.backend.c_str(),x.format.c_str(),
   x.channels,x.sample_rate,x.buffer_frames,x.periods,x.gain_db_x10,
   x.retry_max,s.state.c_str(),s.active.c_str(),
   s.channels_ready,s.fallback?1:0,s.awaiting_device?1:0,
   s.stream_ok?1:0,s.score,s.grade.c_str(),
   x.locked?1:0,x.favorite?1:0,tags_str(x).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %d | %s | %s |\n",
   x.id.c_str(),x.name.c_str(),x.backend.c_str(),x.channels,
   s.state.c_str(),s.grade.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s backend=%s format=%s ch%d rate=%d buffer=%d periods=%d gainX10=%d retry=%d state=%s active=%s channels_ready=%d fallback=%d awaitingDevice=%d streamOk=%d score=%d%s%s%s\n",
   x.id.c_str(),x.name.c_str(),x.backend.c_str(),x.format.c_str(),
   x.channels,x.sample_rate,x.buffer_frames,x.periods,x.gain_db_x10,
   x.retry_max,s.state.c_str(),s.active.c_str(),
   s.channels_ready,s.fallback?1:0,s.awaiting_device?1:0,
   s.stream_ok?1:0,s.score,s.grade.c_str(),
   x.locked?" locked":"",s.permission_denied?" PERMISSION-DENIED":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-CAPDEPTH-2\n";
 o<<"safety txOff=1 intentOnly=1 modelOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-CAPDEPTH-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-CAPDEPTH-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-CAPDEPTH-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-CAPDEPTH-2"))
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
  o<<"\n"<<x.id<<" backend "<<x.backend<<" ch"<<x.channels
   <<" state "<<s.state<<" format "<<s.active
   <<" channels_ready "<<s.channels_ready<<" fallback "<<(s.fallback?1:0)
   <<" grade "<<s.grade<<(s.permission_denied?" permission_denied":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*backend,*format;int channels,rate,buffer,periods;};
 static const Base bases[]={
  {"concert","wasapi","f32",8,48000,256,4},
  {"theatre","coreaudio","s24",2,48000,512,4},
  {"club","asio","f32",16,48000,128,3},
  {"broadcast","wasapi","s24",4,48000,512,4},
  {"corporate","alsa","s16",2,44100,1024,4},
  {"worship","coreaudio","f32",8,48000,256,4},
  {"festival","asio","f32",32,48000,256,4},
  {"custom","wasapi","f32",8,48000,256,4}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" capture";x.backend=bs->backend;
  x.format=bs->format;x.channels=bs->channels;
  x.sample_rate=bs->rate;
  x.buffer_frames=std::clamp(bs->buffer<< (variant%3),16,8192);
  x.periods=bs->periods;
  x.cpu_pct=std::clamp(25+energy/2,0,100);
  x.level_pct=std::clamp(35+energy/3,0,100);
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.note="proposta AI deterministica, device simulato da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&tg:x.tags)if(std::find(q.tags.begin(),q.tags.end(),tg)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(s.permission_denied)score-=40;
  if(s.awaiting_device)score-=40;
  if(s.fallback)score-=15;
  if(!s.safety_ok)score-=30;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "backend/formato scopo + tag preferiti + fit negoziazione/latenza simulata"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.permission_denied?" permission_denied":"")
  <<" backend "<<p.profile.backend<<" ch"<<p.profile.channels
  <<" state "<<s.state<<" format "<<s.active
  <<" channels_ready "<<s.channels_ready<<" fallback "<<(s.fallback?1:0)
  <<" stream_ok "<<(s.stream_ok?1:0)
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
  <<" envelope=canali 1..64, rate set dichiarato, buffer 16..8192, "
    "negoziazione captureback su capability modello, "
    "model only (nessun device aperto, device simulato), "
    "intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(s.permission_denied)return fail(e,"permesso simulato negato: intent capture rifiutato");
 if(s.awaiting_device)return fail(e,"nessun device simulato: intent rifiutato");
 if(s.fallback)return fail(e,"negoziazione fallback: intent rifiutato, correggi profilo");
 if(s.xruns_est>q->xrun_budget_pct)return fail(e,"rischio xrun sopra budget: intent rifiutato");
 if(!s.safety_ok)return fail(e,"drill captureback non verificato: intent rifiutato");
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
   "{\"id\":\"%s\",\"name\":\"%s\",\"kind\":\"%s\",\"backend\":\"%s\","
   "\"format\":\"%s\",\"channels\":%d,\"sampleRate\":%d,\"bufferFrames\":%d,"
   "\"periods\":%d,\"gainDbX10\":%d,\"retryMax\":%d,"
   "\"retryDelayMs\":%d,\"retryMaxDelayMs\":%d,\"xrunBudgetPct\":%d,\"cpuPct\":%d,\"levelPct\":%d,"
   "\"permissionFlag\":%d,\"devicePresent\":%d,\"exclusiveFlag\":%d,\"outputEnabled\":%d,"
   "\"locked\":%s,\"favorite\":%s,\"note\":\"%s\",\"tags\":[",
   jesc(x.id).c_str(),jesc(x.name).c_str(),jesc(x.backend).c_str(),
   jesc(x.backend).c_str(),jesc(x.format).c_str(),x.channels,x.sample_rate,
   x.buffer_frames,x.periods,x.gain_db_x10,x.retry_max,
   x.retry_delay_ms,x.retry_max_delay_ms,x.xrun_budget_pct,x.cpu_pct,
   x.level_pct,x.permission_flag,x.device_present,x.exclusive_flag,
   x.output_enabled,
   x.locked?"true":"false",x.favorite?"true":"false",jesc(x.note).c_str());
  o+=buf;
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';o+='"';o+=jesc(x.tags[k]);o+='"';}
  std::snprintf(buf,sizeof buf,
   "],\"valid\":%s,\"state\":\"%s\",\"active\":\"%s\",\"code\":\"%s\","
   "\"channelsReady\":%d,\"fallback\":%s,\"awaitingDevice\":%s,"
   "\"permissionDenied\":%s,\"streamOk\":%s,\"safetyOk\":%s,\"xrunsEst\":%d,\"levelOutPct\":%d,\"cpuOutPct\":%d,\"latencyUs\":%d,\"callbacks\":%d,\"negotiatedRate\":%d,\"negotiatedChannels\":%d,\"recoveryDelayMs\":%d,"
   "\"warnings\":%d,\"score\":%d,\"grade\":\"%s\"}",
   s.valid?"true":"false",jesc(s.state).c_str(),jesc(s.active).c_str(),
   jesc(s.code).c_str(),s.channels_ready,s.fallback?"true":"false",
   s.awaiting_device?"true":"false",
   s.permission_denied?"true":"false",s.stream_ok?"true":"false",
   s.safety_ok?"true":"false",
   s.xruns_est,s.level_out_pct,s.cpu_out_pct,s.latency_us,s.callbacks,
   s.negotiated_rate,s.negotiated_channels,s.recovery_delay_ms,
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
} // namespace lumen::capdepth

#include "lumen/sharedepth/sharedepth.hpp"
#include "lumen/vidshare/vidshare.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::sharedepth {
namespace {
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"share":o;}
bool num_near(const std::string& t,const std::vector<std::string>& marks,double& out){
 for(auto&m:marks){size_t p=t.find(m);if(p==std::string::npos)continue;
  size_t e=p;while(e>0&&(t[e-1]==' '))e--;size_t b=e;
  while(b>0&&(std::isdigit((unsigned char)t[b-1])||t[b-1]=='.'||t[b-1]==','))b--;
  if(b<e&&e-b<=8){std::string n=t.substr(b,e-b);std::replace(n.begin(),n.end(),',','.');try{out=std::stod(n);return true;}catch(...){}}
  for(size_t i=p+m.size();i<std::min(t.size(),p+m.size()+6);i++){
   if(std::isdigit((unsigned char)t[i])){out=std::stod(t.substr(i));return true;}
   if(t[i]!=' '&&t[i]!=':'&&t[i]!='=')break;}}
 return false;}

unsigned long long profile_hash(const Profile& x){
 unsigned long long h=1469598103934665603ULL;
 auto mix=[&](const std::string& t){for(unsigned char c:t){h^=c;h*=1099511628211ULL;}h^=0xff;h*=1099511628211ULL;};
 mix(x.purpose);mix(x.policy);mix(x.scope);mix(x.description);
 int v[]={x.endpoints,x.quality_target_pct,x.loss_tolerance_pct,x.jitter_frames,
  x.confidence_floor_pct,x.receivers,x.sim_frames,x.sim_budget_ms,
  x.drop_budget,x.width_px,x.reorder_steps,x.packet_cache,
  x.confidence_pct,x.loss_cap_pct,x.ttl_seconds,x.bitrate_pct,
  x.min_headroom_pct,x.error_cap,x.strict_quality,x.confirm_required,
  x.allow_reorder,x.height_px,x.fps,x.mtu_bytes,x.alpha_required,
  x.pixel_format,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
const int kWidths[]={640,854,1280,1600,1920,2560,3840};
bool width_ok(int r){for(int v:kWidths)if(v==r)return true;return false;}
int snap_width(double v){int best=kWidths[0];
 for(int r:kWidths)if(std::abs(r-v)<std::abs(best-v))best=r;return best;}
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.purpose,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}))return bad("purpose non valido");
 if(!in_list(x.policy,{"loopback","shared-memory","srt-model","rtsp-model","webrtc-model"}))return bad("policy non valida (loopback|shared-memory|srt-model|rtsp-model|webrtc-model)");
 if(!in_list(x.scope,{"bidirectional","in","out","monitor"}))return bad("scope non valido (bidirectional|in|out|monitor)");
 if(x.endpoints<1||x.endpoints>8)return bad("endpoints 1..8");
 if(x.quality_target_pct<30||x.quality_target_pct>95)return bad("quality-target 30..95");
 if(x.loss_tolerance_pct<1||x.loss_tolerance_pct>20)return bad("loss tolerance 1..20");
 if(x.jitter_frames<1||x.jitter_frames>32)return bad("jitter frames 1..32");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.receivers<0||x.receivers>8)return bad("receivers 0..8");
 if(x.sim_frames<1||x.sim_frames>32)return bad("sim frames 1..32");
 if(x.sim_budget_ms<10||x.sim_budget_ms>2000)return bad("sim budget 10..2000ms");
 if(x.drop_budget<0||x.drop_budget>64)return bad("drop budget 0..64");
 if(!width_ok(x.width_px))return bad("width non standard (640..3840)");
 if(x.reorder_steps<0||x.reorder_steps>3)return bad("reorder steps 0..3");
 if(x.packet_cache<0||x.packet_cache>128)return bad("packet cache 0..128");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.loss_cap_pct<0||x.loss_cap_pct>100)return bad("error cap pct 0..100");
 if(x.ttl_seconds<0||x.ttl_seconds>120)return bad("ttl seconds 0..120");
 if(x.bitrate_pct<5||x.bitrate_pct>100)return bad("bitrate pct 5..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.error_cap<0||x.error_cap>4096)return bad("error cap 0..4096");
 if((x.strict_quality!=0&&x.strict_quality!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_reorder!=0&&x.allow_reorder!=1))return bad("flag share 0/1");
 if(x.height_px<240||x.height_px>2160||x.height_px%2)return bad("height 240..2160 pari");
 if(x.fps<1||x.fps>120)return bad("fps 1..120");
 if(x.mtu_bytes<256||x.mtu_bytes>9000)return bad("mtu 256..9000");
 if(x.alpha_required!=0&&x.alpha_required!=1)return bad("alpha-required 0/1");
 if(x.pixel_format<0||x.pixel_format>4)return bad("pixel-format 0..4");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, modello in memoria)");
 return true;
}
namespace {
// Declared channel model per transport policy: loss scale (permille
// per loss_tolerance unit), base latency, NACK retransmit modelled.
// Model values for the in-memory probe, not wire measurements.
struct Transport { int loss_scale; double latency_ms; bool nack; };
Transport transport_of(const Profile& x){
 if(x.policy=="shared-memory")return {0,0.5,false};
 if(x.policy=="srt-model")return {1,12.0,true};
 if(x.policy=="rtsp-model")return {2,25.0,false};
 if(x.policy=="webrtc-model")return {3,8.0,true};
 return {0,1.0,false};}  // loopback
} // namespace
ShareMetrics share_metrics_uncached(const Profile& x){
 ShareMetrics m;
 // Real lumen::vidshare probe: negotiate the offered format against
 // declared receiver caps, then packetize bounded synthetic frames
 // (320px wide, aspect kept), run the deterministic channel sim
 // (loss/reorder/latency), reassemble with CRC checks, NACK-retry
 // missing chunks where the policy models it, jitter-buffer playout.
 namespace vs=lumen::vidshare;
 Transport tr=transport_of(x);
 vs::Format offer;
 offer.width=x.width_px; offer.height=x.height_px;
 offer.fps=(double)x.fps;
 offer.pixel=(vs::PixelFormat)clampi(x.pixel_format,0,4);
 offer.alpha=x.alpha_required!=0||vs::formatHasAlpha(offer.pixel);
 offer.alphaRequired=x.alpha_required!=0;
 vs::ReceiverCaps caps;
 caps.maxWidth=1920; caps.maxHeight=1080; caps.maxFps=60.0;
 caps.alphaSupport=x.scope!="monitor";  // monitor receivers: no alpha
 caps.maxMbps=vs::estimateMbps(offer,x.mtu_bytes)*(x.bitrate_pct/80.0);
 int endpoints=clampi(x.endpoints,1,8);
 int nego_ok=0; vs::Negotiation nego;
 for(int e=0;e<endpoints;e++){
  nego=vs::negotiate(offer,caps,x.mtu_bytes);
  if(nego.accepted)nego_ok++;}
 m.negotiations=endpoints; m.negotiations_ok=nego_ok;
 m.est_mbps_x100=(int)std::lround(nego.estMbps*100.0);
 // Bounded probe frame at negotiated aspect/pixel format.
 int pw=std::min(320,nego.accepted?nego.format.width:offer.width);
 int ph=std::max(16,(int)std::lround((double)pw*
   (nego.accepted?nego.format.height:offer.height)/
   std::max(1,nego.accepted?nego.format.width:offer.width)))&~1;
 vs::Format pf=nego.accepted?nego.format:offer;
 pf.width=pw; pf.height=ph;
 std::size_t frame_bytes=pf.frameBytes();
 int frames=std::max(1,x.sim_frames);
 vs::ChannelSim sim;
 sim.dropPermille=tr.loss_scale*x.loss_tolerance_pct;
 sim.reorderWindow=x.allow_reorder?x.reorder_steps*4:0;
 sim.baseLatencyMs=tr.latency_ms;
 sim.jitterMs=0.5*x.loss_tolerance_pct;
 sim.seed=12345u+(unsigned)x.endpoints*131u+(unsigned)x.width_px;
 vs::Reassembler rx;
 vs::JitterBuffer jitter(std::max(1,x.jitter_frames),40.0);
 int packets_total=0,packets_dropped=0,reordered=0,frames_ok=0;
 int frames_received=0,retransmitted=0;
 unsigned long long h=1469598103934665603ULL;
 double frame_dur_us=1e6/std::max(1,x.fps);
 for(int i=0;i<frames;i++){
  std::vector<std::uint8_t> frame(frame_bytes);
  for(std::size_t b=0;b<frame.size();b++)
   frame[b]=(std::uint8_t)((b*31+(std::size_t)i*17+(b>>8))&0xFF);
  auto packets=vs::packetize(1,(std::uint64_t)i,
    (std::int64_t)(i*frame_dur_us),i%30==0,frame,x.mtu_bytes);
  packets_total+=(int)packets.size();
  bool done=false;
  auto deliver=[&](const vs::ChannelResult& ch){
   packets_dropped+=ch.dropped; reordered+=ch.reordered;
   for(auto&d:ch.delivered){
    if(rx.add(d.packet)){
     auto c=rx.takeCompleted(); done=true; frames_received++;
     if(c.crcOk)frames_ok++;
     h^=vs::crc32(c.frame); h*=1099511628211ULL;
     vs::JitterBuffer::Frame jf;
     jf.seq=c.frameSeq; jf.ptsUs=c.timestampUs;
     jf.arrivalUs=d.arrivalUs; jf.crcOk=c.crcOk; jf.bytes=c.frame.size();
     jitter.push(jf);}}};
  deliver(vs::transmitSim(packets,sim,(std::int64_t)(i*frame_dur_us)));
  for(int round=0;tr.nack&&round<3&&!done;round++){
   auto missing=rx.missingChunks((std::uint64_t)i);
   if(missing.empty())break;
   std::vector<vs::Packet> retry;
   for(int idx:missing)if(idx>=0&&idx<(int)packets.size())
     retry.push_back(packets[(std::size_t)idx]);
   retransmitted+=(int)retry.size();
   vs::ChannelSim rs=sim;
   rs.seed=sim.seed+(std::uint32_t)(i*7+round+1);
   deliver(vs::transmitSim(retry,rs,
     (std::int64_t)((i+round+1)*frame_dur_us)));}
  jitter.popDue((std::int64_t)((i+1)*frame_dur_us)+40000);}
 int late=(int)jitter.droppedLate();
 int overflow=(int)jitter.droppedOverflow();
 int corrupt=(int)rx.corrupt();
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",h);m.checksum=buf;
 m.packets_total=packets_total;
 m.packets_dropped=packets_dropped;
 m.packets_ok=std::max(0,packets_total-packets_dropped);
 m.frames_ok=frames_ok; m.frames_received=frames_received;
 m.frames_lost=std::max(0,frames-frames_ok);
 m.reordered_packets=reordered;
 m.error_packets=packets_dropped+corrupt+late+overflow;
 m.events=retransmitted+reordered;
 m.coverage_pct=packets_total
   ?clampi((int)std::lround(100.0*m.packets_ok/packets_total),0,100):0;
 m.endpoints_used=endpoints;
 m.receivers_seen=std::min(x.receivers,endpoints);
 m.missing_receivers=x.receivers>endpoints?x.receivers-endpoints:0;
 m.reorder_receivers=(x.allow_reorder&&x.reorder_steps>0)
   ?std::min(x.receivers,endpoints):0;
 m.eff_coverage_pct=m.coverage_pct;
 m.eff_quality_target_pct=x.quality_target_pct; m.eff_receivers=x.receivers;
 m.eff_loss_tolerance_pct=x.loss_tolerance_pct;
 m.transport_name=x.policy; m.scope_kind=x.scope;
 bool cache_ok=x.packet_cache==0||endpoints<=x.packet_cache;
 m.share_ok=nego_ok>0&&cache_ok&&frames_ok>0;
 double cost=packets_total*0.002+frames*0.05;  // declared CPU cost ms
 m.eff_headroom_pct=x.sim_budget_ms>0
  ?clampi((int)std::lround(100.0*(x.sim_budget_ms-cost)/x.sim_budget_ms),-100,100):0;
 m.within_budget=m.share_ok&&x.receivers>0&&m.error_packets<=x.error_cap&&
  m.coverage_pct>=x.quality_target_pct&&cost<=x.sim_budget_ms&&
  (!x.strict_quality||m.coverage_pct>=std::min(95,x.quality_target_pct+5));
 std::vector<std::string> codes;
 if(packets_dropped>x.drop_budget&&x.drop_budget>0)codes.push_back("drops-over-budget");
 if(x.drop_budget==0&&packets_dropped>0)codes.push_back("drop-budget-zero");
 if(m.error_packets>x.error_cap)codes.push_back("error-packets-over-cap");
 if(packets_total>0&&100*packets_dropped/packets_total>x.loss_cap_pct)
   codes.push_back("loss-pct-over-cap");
 if(reordered>0&&x.loss_tolerance_pct<3)codes.push_back("reordered-present");
 if(m.coverage_pct<x.quality_target_pct)codes.push_back("quality-below-target");
 if(m.reorder_receivers>0&&!x.allow_reorder)codes.push_back("reorder-not-allowed");
 if(x.receivers==0)codes.push_back("no-receiver");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.share_ok)codes.push_back("share-incomplete");
 if(!cache_ok)codes.push_back("packet-cache-over");
 if(x.reorder_steps>0&&x.allow_reorder&&m.reorder_receivers==0)
  codes.push_back("reorder-not-observed");
 if(x.strict_quality&&m.coverage_pct<std::min(95,x.quality_target_pct+5))
  codes.push_back("strict-quality-missing");
 if(m.frames_lost>0)codes.push_back("frames-lost");
 if(nego_ok==0)codes.push_back("negotiation-rejected");
 if(x.alpha_required&&!vs::formatHasAlpha(offer.pixel))
  codes.push_back("alpha-required-no-alpha-format");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}

ShareMetrics share_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,ShareMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 ShareMetrics m=share_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=share_metrics(x);
 s.coverage_pct=m.coverage_pct;
 s.frames_ok=m.frames_ok;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&(m.reorder_receivers==0||x.allow_reorder==1);
 int w=0;
 if(x.jitter_frames>x.packet_cache&&x.packet_cache>0)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.coverage_pct<x.quality_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.error_packets>x.error_cap)w++;
 if(x.receivers==0)w++;
 if(x.drop_budget==0)w++;
 if(x.ttl_seconds==0&&x.reorder_steps>0)w++;
 if(x.packet_cache==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.sim_budget_ms>100)w++;
 s.warnings=w;
 s.score=clampi((m.coverage_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.error_packets<=x.error_cap&&m.within_budget&&m.coverage_pct>=x.quality_target_pct&&x.receivers>0&&
   (m.reorder_receivers==0||x.allow_reorder==1);
 s.state=!s.valid?"blocked":s.stageable&&w<=2?"ready":"review";
 return s;
}
Stats stats(const Profile& x){
 // Pure deterministic function of the profile: memoize (registry
 // state/report/search recompute stats for every row on each call).
 static std::unordered_map<unsigned long long,Stats> cache;
 unsigned long long k=profile_hash(x);
 k^=(!x.id.empty()&&x.id.find_first_of(" |,\n")==std::string::npos?0x9e3779b97f4a7c15ULL:0);
 k^=(x.name.empty()?0:0xc2b2ae3d27d4eb4fULL);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 Stats s=stats_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,s);
 return s;
}
Profile generate(std::string_view description,std::string_view purpose){
 Profile p;std::string t=lower(description);int signals=0;
 p.description=std::string(description);
 p.purpose=in_list(purpose,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"})?std::string(purpose):"custom";
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"concerto","concert"},{"concert","concert"},{"teatro","theatre"},{"theatre","theatre"},{"theater","theatre"},
   {"club","club"},{"discoteca","club"},{"tv","broadcast"},{"broadcast","broadcast"},{"azienda","corporate"},{"corporate","corporate"},
   {"chiesa","worship"},{"worship","worship"},{"festival","festival"},{"matrimonio","corporate"},{"wedding","corporate"}})
  if(has(t,k.first)){p.purpose=k.second;signals++;break;}
 // transport policy keywords; stream start/output is never inferred
 if(has(t,"webrtc")||has(t,"web rtc")){p.policy="webrtc-model";signals++;}
 else if(has(t,"rtsp")){p.policy="rtsp-model";signals++;}
 else if(has(t,"srt")){p.policy="srt-model";signals++;}
 else if(has(t,"memoria condivisa")||has(t,"shared memory")||has(t,"shared-memory")){p.policy="shared-memory";signals++;}
 else if(has(t,"loopback")||has(t,"locale")||has(t,"local")){p.policy="loopback";signals++;}
 if(has(t,"bidirezionale")||has(t,"bidirectional")){p.scope="bidirectional";signals++;}
 else if(has(t,"monitoraggio")||has(t,"monitor")){p.scope="monitor";signals++;}
 else if(has(t,"ingresso")||has(t,"ricevi")||has(t,"receive")||has(t,"input")){p.scope="in";signals++;}
 else if(has(t,"uscita")||has(t,"invia a")||has(t,"send to")||has(t,"output")){p.scope="out";signals++;}
 if(has(t,"accendi")||has(t,"turn on")||has(t,"avvia stream")||has(t,"start streaming")||
    has(t,"physical output")||has(t,"invia dmx")||has(t,"send dmx")||has(t,"trasmetti ora")){
  p.note="avvio/output non inferiti: TX OFF, solo modello in memoria";signals++;}
 if(has(t,"senza riordino")||has(t,"no reorder")){
  p.allow_reorder=0;p.reorder_steps=0;signals++;}
 if(has(t,"qualita rigorosa")||has(t,"strict quality")||has(t,"molto affidabile")){
  p.strict_quality=1;p.quality_target_pct=85;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"leggero")||has(t,"lightweight")||has(t,"rapido")||has(t,"quick")){
  p.endpoints=2;p.receivers=1;p.sim_frames=3;p.width_px=1280;p.height_px=720;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.quality_target_pct=85;p.loss_tolerance_pct=5;p.strict_quality=1;signals++;}
 if(has(t,"tour")||has(t,"arena")||has(t,"stadio")){
  p.receivers=6;p.jitter_frames=12;p.endpoints=6;signals++;}
 if(has(t,"alta qualita")||has(t,"high quality")){p.bitrate_pct=95;p.quality_target_pct=90;signals++;}
 if(has(t,"energia potente")){p.bitrate_pct=95;signals++;}
 if(has(t,"delicato")||has(t,"calmo")){p.bitrate_pct=60;signals++;}
 if(has(t,"bassa latenza")||has(t,"low latency")){p.jitter_frames=2;p.loss_tolerance_pct=2;signals++;}
 if(has(t,"alpha")||has(t,"trasparenza")||has(t,"transparency")){
  p.alpha_required=1;p.pixel_format=1;signals++;}
 if(has(t,"senza alpha")||has(t,"no alpha")){p.alpha_required=0;p.pixel_format=0;signals++;}
 if(has(t,"4k")||has(t,"2160")){p.width_px=3840;p.height_px=2160;signals++;}
 else if(has(t,"1440")||has(t,"qhd")){p.width_px=2560;p.height_px=1440;signals++;}
 else if(has(t,"1080")||has(t,"full hd")){p.width_px=1920;p.height_px=1080;signals++;}
 else if(has(t,"720")){p.width_px=1280;p.height_px=720;signals++;}
 else if(has(t,"480")){p.width_px=854;p.height_px=480;signals++;}
 double v=0;
 if(num_near(t,{"endpoint","stream","flussi","sorgenti"},v)&&v>=1&&v<=8){p.endpoints=(int)v;signals++;}
 if(num_near(t,{"ricevitori","receivers","destinazioni"},v)&&v>=0&&v<=8){p.receivers=(int)v;signals++;}
 if(num_near(t,{"fps"},v)&&v>=1&&v<=120){p.fps=(int)v;signals++;}
 if(num_near(t,{"mtu"},v)&&v>=256&&v<=9000){p.mtu_bytes=(int)v;signals++;}
 if(num_near(t,{"frame","fotogrammi"},v)&&v>=1&&v<=32){p.sim_frames=(int)v;signals++;}
 if(num_near(t,{"perdita","loss"},v)&&v>=1&&v<=20){p.loss_tolerance_pct=(int)v;signals++;}
 if(num_near(t,{"larghezza","width"},v)&&v>=640&&v<=3840){p.width_px=snap_width(v);signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="share-"+slug(p.purpose+"-"+p.policy+"-"+p.scope);
 p.name=p.purpose+" "+p.policy+" "+p.scope+" share";
 p.tags={p.purpose,p.policy,p.scope};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto tour sharing loopback bidirezionale 1080p 50 fps 4 ricevitori, chiedimi prima","concert"));
 profiles_.back().id="share-concert-loopback";profiles_.back().name="Concert Share Loopback Bidirectional";profiles_.back().favorite=true;
 add(generate("DJ club sharing srt uscita rapido 720p","club"));
 profiles_.back().id="share-club-srt";profiles_.back().name="Club Share SRT-model Out";
 add(generate("spettacolo teatrale sharing rtsp ingresso preciso accurato alpha","theatre"));
 profiles_.back().id="share-theatre-rtsp";profiles_.back().name="Theatre Share RTSP-model In";profiles_.back().locked=true;
 add(generate("broadcast studio sharing webrtc bidirezionale qualita rigorosa 1080p","broadcast"));
 profiles_.back().id="share-broadcast-webrtc";profiles_.back().name="Broadcast Share WebRTC-model Bidirectional";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert Share";templates_.back().locked=false;
 log("init 4 profili share generati da descrizione");
}
const Profile* Registry::find(std::string_view id)const{for(auto&p:profiles_)if(p.id==id)return&p;return nullptr;}
Profile* Registry::find_mut(std::string_view id){for(auto&p:profiles_)if(p.id==id)return&p;return nullptr;}
bool Registry::upsert(Profile x,std::string* err){
 if(!validate(x,err))return false;
 if(auto* e=find_mut(x.id)){if(e->locked&&!(x==*e)){if(err)*err="profilo bloccato";return false;}*e=std::move(x);}
 else profiles_.push_back(std::move(x));
 log("upsert");return true;
}
bool Registry::remove(std::string_view id,std::string* err){
 auto* p=find_mut(id);if(!p){if(err)*err="non trovato";return false;}
 if(p->locked){if(err)*err="profilo bloccato";return false;}
 profiles_.erase(std::remove_if(profiles_.begin(),profiles_.end(),[&](auto&q){return q.id==id;}),profiles_.end());
 log("remove "+std::string(id));return true;
}
bool Registry::duplicate(std::string_view id,std::string nid,std::string* err){
 auto* p=find(id);if(!p){if(err)*err="non trovato";return false;}
 if(find(nid)){if(err)*err="id gia esistente";return false;}
 Profile c=*p;c.id=nid;c.name=p->name+" copy";c.locked=false;
 if(!validate(c,err))return false;profiles_.push_back(std::move(c));log("duplicate");return true;
}
bool Registry::rename(std::string_view id,std::string name,std::string* err){
 auto* p=find_mut(id);if(!p||name.empty()){if(err)*err="rename non valido";return false;}
 if(p->locked){if(err)*err="profilo bloccato";return false;}p->name=std::move(name);log("rename");return true;
}
bool Registry::move(std::string_view id,int delta,std::string* err){
 int i=-1;for(int k=0;k<(int)profiles_.size();k++)if(profiles_[k].id==id)i=k;
 if(i<0){if(err)*err="non trovato";return false;}
 int j=clampi(i+delta,0,(int)profiles_.size()-1);
 Profile p=profiles_[i];profiles_.erase(profiles_.begin()+i);profiles_.insert(profiles_.begin()+j,std::move(p));
 log("move");return true;
}
bool Registry::set_locked(std::string_view id,bool v,std::string* err){auto*p=find_mut(id);if(!p){if(err)*err="non trovato";return false;}p->locked=v;log("lock");return true;}
bool Registry::set_favorite(std::string_view id,bool v,std::string* err){auto*p=find_mut(id);if(!p){if(err)*err="non trovato";return false;}p->favorite=v;log("favorite");return true;}
bool Registry::set_note(std::string_view id,std::string note,std::string* err){auto*p=find_mut(id);if(!p){if(err)*err="non trovato";return false;}if(p->locked){if(err)*err="profilo bloccato";return false;}p->note=std::move(note);log("note");return true;}
BatchResult Registry::batch(const std::vector<std::string>& ids,std::string_view op,std::string_view arg,int num){
 BatchResult r;std::set<std::string> seen;
 for(auto&id:ids){if(!seen.insert(id).second)continue;
  auto* p=find_mut(id);if(!p){r.missing++;continue;}
  if(op=="favorite"||op=="unfavorite"){bool v=op=="favorite";if(p->favorite!=v){p->favorite=v;r.changed++;}continue;}
  if(op=="lock"||op=="unlock"){bool v=op=="lock";if(p->locked!=v){p->locked=v;r.changed++;}continue;}
  if(p->locked){r.skipped_locked++;continue;}
  Profile c=*p;bool done=true;
  if(op=="delete"){std::string e;if(remove(id,&e))r.changed++;continue;}
  else if(op=="add-tag"){if(std::find(c.tags.begin(),c.tags.end(),arg)==c.tags.end()&&!arg.empty())c.tags.emplace_back(arg);else done=false;}
  else if(op=="remove-tag"){auto it=std::find(c.tags.begin(),c.tags.end(),arg);if(it!=c.tags.end())c.tags.erase(it);else done=false;}
  else if(op=="prefix-name"){if(!arg.empty())c.name=std::string(arg)+c.name;else done=false;}
  else if(op=="endpoints")c.endpoints=clampi(c.endpoints+num,1,8);
  else if(op=="quality-target")c.quality_target_pct=clampi(c.quality_target_pct+num,30,95);
  else if(op=="loss-tolerance")c.loss_tolerance_pct=clampi(c.loss_tolerance_pct+num,1,20);
  else if(op=="jitter-frames")c.jitter_frames=clampi(c.jitter_frames+num,1,32);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="receivers")c.receivers=clampi(c.receivers+num,0,8);
  else if(op=="sim-frames")c.sim_frames=clampi(c.sim_frames+num,1,32);
  else if(op=="sim-budget")c.sim_budget_ms=clampi(c.sim_budget_ms+num,10,2000);
  else if(op=="drop-budget")c.drop_budget=clampi(c.drop_budget+num,0,64);
  else if(op=="width-px"){int idx=0;for(int i=0;i<7;i++)if(kWidths[i]==c.width_px)idx=i;c.width_px=kWidths[clampi(idx+num,0,6)];}
  else if(op=="reorder-steps")c.reorder_steps=clampi(c.reorder_steps+num,0,3);
  else if(op=="packet-cache")c.packet_cache=clampi(c.packet_cache+num,0,128);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="loss-cap-pct")c.loss_cap_pct=clampi(c.loss_cap_pct+num,0,100);
  else if(op=="ttl-seconds")c.ttl_seconds=clampi(c.ttl_seconds+num,0,120);
  else if(op=="bitrate")c.bitrate_pct=clampi(c.bitrate_pct+num,5,100);
  else if(op=="error-cap")c.error_cap=clampi(c.error_cap+num,0,4096);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="purpose")c.purpose=std::string(arg);
  else if(op=="policy")c.policy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="strict-quality")c.strict_quality=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-reorder")c.allow_reorder=num?1:0;
  else if(op=="height")c.height_px=clampi(c.height_px+num*2,240,2160);
  else if(op=="fps")c.fps=clampi(c.fps+num,1,120);
  else if(op=="mtu")c.mtu_bytes=clampi(c.mtu_bytes+num,256,9000);
  else if(op=="alpha-required")c.alpha_required=num?1:0;
  else if(op=="pixel-format")c.pixel_format=clampi(c.pixel_format+num,0,4);
  else done=false;
  if(done&&validate(c)&&!(c==*p)){*p=std::move(c);r.changed++;}
 }
 log("batch "+std::string(op));return r;
}
std::vector<Profile> Registry::search(std::string_view text,int sort_idx,bool desc,std::string_view tag,bool fav,bool locked)const{
 std::vector<Profile> o;std::string t=lower(text);
 for(auto&p:profiles_){
  if(fav&&!p.favorite)continue;if(locked&&!p.locked)continue;
  if(!tag.empty()&&std::find(p.tags.begin(),p.tags.end(),tag)==p.tags.end())continue;
  if(!t.empty()&&lower(p.id+" "+p.name+" "+p.purpose+" "+p.policy+" "+p.scope+" "+p.description+" "+p.note).find(t)==std::string::npos)continue;
  o.push_back(p);}
 if(sort_idx==0){if(desc)std::reverse(o.begin(),o.end());return o;}
 // decorate-sort: key computed once per profile (score runs the probe)
 std::vector<double> keys;keys.reserve(o.size());
 for(auto&p:o)keys.push_back(sort_idx==1?p.endpoints:sort_idx==2?p.quality_target_pct:
  sort_idx==3?p.sim_frames:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.reorder_steps:sort_idx==6?stats(p).score:0);
 std::vector<size_t> idx(o.size());for(size_t i=0;i<o.size();i++)idx[i]=i;
 std::stable_sort(idx.begin(),idx.end(),[&](size_t a,size_t b){
  if(sort_idx==7)return desc?lower(o[a].name)>lower(o[b].name):lower(o[a].name)<lower(o[b].name);
  return desc?keys[a]>keys[b]:keys[a]<keys[b];});
 std::vector<Profile> sorted;sorted.reserve(o.size());
 for(size_t i:idx)sorted.push_back(o[i]);
 return sorted;
}

std::vector<std::string> Registry::diagnostics()const{
 // Memoize on a registry fingerprint (state_json/ai_read call this
 // on every render; metrics themselves are already memoized).
 static std::unordered_map<unsigned long long,std::vector<std::string>> cache;
 unsigned long long h=1469598103934665603ULL;
 for(auto&p:profiles_){h^=profile_hash(p);h*=1099511628211ULL;
  for(unsigned char c:p.name){h^=c;h*=1099511628211ULL;}
  for(auto&t:p.tags)for(unsigned char c:t){h^=c;h*=1099511628211ULL;}}
 auto it=cache.find(h);
 if(it!=cache.end())return it->second;
 auto o=diagnostics_uncached();
 if(cache.size()>4096)cache.clear();
 cache.emplace(h,o);
 return o;
}
std::vector<std::string> Registry::diagnostics_uncached()const{
 std::vector<std::string> o;
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo share");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.purpose+"/"+p.policy+"/"+p.scope]++;
  auto m=share_metrics(p);
  if(p.jitter_frames>p.packet_cache&&p.packet_cache>0)o.push_back(p.id+": jitter frames oltre packet cache");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.coverage_pct<p.quality_target_pct)o.push_back(p.id+": delivered sotto quality-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom share sotto il minimo");
  if(m.error_packets>p.error_cap)o.push_back(p.id+": pacchetti errore oltre cap");
  if(p.receivers==0)o.push_back(p.id+": nessun ricevitore dichiarato");
  if(p.drop_budget==0&&m.packets_dropped>0)o.push_back(p.id+": drop budget zero con drop nel probe");
  if(m.missing_receivers>0)o.push_back(p.id+": ricevitori oltre gli endpoint nel probe");
  if(m.receivers_seen<p.receivers)o.push_back(p.id+": ricevitori dichiarati oltre gli endpoint usati, non tutti esercitati nel probe");
  if(p.bitrate_pct<40)o.push_back(p.id+": budget banda basso, negoziazione a rischio");
  if(p.ttl_seconds==0&&p.reorder_steps>0)o.push_back(p.id+": ttl discovery zero con reorder steps");
  if(p.packet_cache==0)o.push_back(p.id+": packet cache zero");
  if(p.description.empty())o.push_back(p.id+": descrizione share assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.sim_budget_ms>100)o.push_back(p.id+": sim budget oltre 100ms");
  if(m.negotiations_ok==0)o.push_back(p.id+": negoziazione rifiutata nel probe vidshare");
  if(p.alpha_required&&p.pixel_format!=1&&p.pixel_format!=2)o.push_back(p.id+": alpha richiesta con formato senza alpha");
  if(p.fps>60)o.push_back(p.id+": fps oltre cap ricevitore 60, clamp in negoziazione");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo purpose/policy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,purpose,policy,scope,endpoints,quality_target,loss_tolerance,jitter_frames,confidence_floor,receivers,sim_frames,sim_budget_ms,drop_budget,width_px,reorder_steps,packet_cache,confidence,coverage,frames_ok,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.purpose<<","<<p.policy<<","<<p.scope<<","<<p.endpoints<<","<<p.quality_target_pct<<","<<p.loss_tolerance_pct<<","<<p.jitter_frames<<","<<p.confidence_floor_pct<<","<<p.receivers<<","<<p.sim_frames<<","<<p.sim_budget_ms<<","<<p.drop_budget<<","<<p.width_px<<","<<p.reorder_steps<<","<<p.packet_cache<<","<<p.confidence_pct<<","<<s.coverage_pct<<","<<s.frames_ok<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Video share (S20.03, TX OFF, modello vidshare in memoria)\n\n| id | name | purpose | policy | coverage | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.purpose<<" | "<<p.policy<<" | "<<s.coverage_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili share: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.purpose<<"/"<<p.policy<<"/"<<p.scope<<" ] endpoints "<<p.endpoints<<" qualityTarget "<<p.quality_target_pct<<"% simFrames "<<p.sim_frames<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.purpose<<"|"<<p.policy<<"|"<<p.scope
  <<"|"<<p.endpoints<<"|"<<p.quality_target_pct<<"|"<<p.loss_tolerance_pct<<"|"<<p.jitter_frames<<"|"<<p.confidence_floor_pct
  <<"|"<<p.receivers<<"|"<<p.sim_frames<<"|"<<p.sim_budget_ms<<"|"<<p.drop_budget<<"|"<<p.width_px
  <<"|"<<p.reorder_steps<<"|"<<p.packet_cache<<"|"<<p.confidence_pct<<"|"<<p.loss_cap_pct<<"|"<<p.ttl_seconds
  <<"|"<<p.bitrate_pct<<"|"<<p.min_headroom_pct<<"|"<<p.error_cap<<"|"<<p.strict_quality
  <<"|"<<p.confirm_required<<"|"<<p.allow_reorder<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0)
  <<"|"<<p.height_px<<"|"<<p.fps<<"|"<<p.mtu_bytes<<"|"<<p.alpha_required<<"|"<<p.pixel_format;return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.purpose=t[3];p.policy=t[4];p.scope=t[5];
  p.endpoints=std::stoi(t[6]);p.quality_target_pct=std::stoi(t[7]);p.loss_tolerance_pct=std::stoi(t[8]);
  p.jitter_frames=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.receivers=std::stoi(t[11]);
  if(v1){p.sim_frames=6;p.sim_budget_ms=16;p.drop_budget=4;p.width_px=1920;
   p.reorder_steps=1;p.packet_cache=32;p.confidence_pct=80;p.loss_cap_pct=10;p.ttl_seconds=30;
   p.bitrate_pct=80;p.min_headroom_pct=10;p.error_cap=512;p.strict_quality=1;
   p.confirm_required=1;p.allow_reorder=1;p.output_enabled=0;}
  else{p.sim_frames=std::stoi(t[12]);p.sim_budget_ms=std::stoi(t[13]);
   p.drop_budget=std::stoi(t[14]);p.width_px=std::stoi(t[15]);
   p.reorder_steps=std::stoi(t[16]);p.packet_cache=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.loss_cap_pct=std::stoi(t[19]);
   p.ttl_seconds=std::stoi(t[20]);p.bitrate_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.error_cap=std::stoi(t[23]);
   p.strict_quality=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_reorder=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";
   if(t.size()>37){p.height_px=std::stoi(t[33]);p.fps=std::stoi(t[34]);
    p.mtu_bytes=std::stoi(t[35]);p.alpha_required=std::stoi(t[36]);
    p.pixel_format=std::stoi(t[37]);}}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-SHAREDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\nprobeOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-SHAREDEPTH-2"&&lines[0]!="LUMEN-SHAREDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-SHAREDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("modelOnly=",0)==0||l.rfind("probeOnly=",0)==0)continue;
  if(l.rfind("P|",0)==0){Profile p;if(!parse_line(l,p,v1)){if(err)*err="riga profilo corrotta";return false;}np.push_back(std::move(p));}
  else if(l.rfind("T|",0)==0){Profile p;if(!parse_line("P"+l.substr(1),p,v1)){if(err)*err="riga template corrotta";return false;}nt.push_back(std::move(p));}
  else if(l.rfind("S|",0)==0){auto t=split_raw(l,'|');if(t.size()<3){if(err)*err="saved search corrotta";return false;}ns.emplace_back(unesc(t[1]),unesc(t[2]));}
  else if(l.rfind("X|",0)==0)nx.push_back(unesc(l.substr(2)));
  else{if(err)*err="riga sconosciuta nel codec";return false;}}
 profiles_=std::move(np);templates_=std::move(nt);saved_=std::move(ns);teach_excluded_=std::move(nx);
 log("decode");return true;
}
bool Registry::import_policy(std::string_view data,int policy,std::string* err,BatchResult* counts){
 Registry tmp;if(!tmp.decode(data,err))return false;
 BatchResult r;
 for(auto&p:tmp.profiles_){
  auto* e=find_mut(p.id);
  if(!e){profiles_.push_back(p);r.changed++;continue;}
  if(policy==0){r.missing++;continue;}               // reject
  if(policy==1){r.missing++;continue;}               // skip existing
  if(policy==2){if(e->locked){r.skipped_locked++;continue;}*e=p;r.changed++;}  // replace unlocked
  else if(policy==3){Profile c=p;c.id=p.id+"-imp";int k=2;while(find(c.id))c.id=p.id+"-imp"+std::to_string(k++);
   c.locked=false;profiles_.push_back(std::move(c));r.changed++;}               // rename incoming
  else{if(err)*err="policy non valida";return false;}}
 if(counts)*counts=r;log("import policy "+std::to_string(policy));return true;
}
bool Registry::add_template_from(std::string_view pid,std::string tid,std::string name,std::string* err){
 auto*p=find(pid);if(!p){if(err)*err="non trovato";return false;}
 for(auto&t:templates_)if(t.id==tid){if(err)*err="template gia esistente";return false;}
 Profile c=*p;c.id=tid;c.name=name.empty()?p->name:name;c.locked=false;
 if(!validate(c,err))return false;templates_.push_back(std::move(c));log("tpl-add");return true;
}
bool Registry::rename_template(std::string_view tid,std::string name,std::string* err){
 for(auto&t:templates_)if(t.id==tid){if(name.empty()){if(err)*err="nome vuoto";return false;}t.name=std::move(name);log("tpl-rename");return true;}
 if(err)*err="template non trovato";return false;
}
bool Registry::remove_template(std::string_view tid,std::string* err){
 size_t n=templates_.size();
 templates_.erase(std::remove_if(templates_.begin(),templates_.end(),[&](auto&t){return t.id==tid;}),templates_.end());
 if(templates_.size()==n){if(err)*err="template non trovato";return false;}log("tpl-remove");return true;
}
bool Registry::instantiate_template(std::string_view tid,std::string id,std::string name,std::string* err){
 for(auto&t:templates_)if(t.id==tid){if(find(id)){if(err)*err="id gia esistente";return false;}
  Profile c=t;c.id=id;c.name=name.empty()?t.name:name;c.locked=false;
  if(!validate(c,err))return false;profiles_.push_back(std::move(c));log("tpl-inst");return true;}
 if(err)*err="template non trovato";return false;
}
bool Registry::save_search(std::string name,std::string query,std::string* err){
 if(name.empty()){if(err)*err="nome ricerca vuoto";return false;}
 for(auto&[n,q]:saved_)if(n==name){q=query;log("saved-save");return true;}
 saved_.emplace_back(std::move(name),std::move(query));log("saved-save");return true;
}
std::optional<std::string> Registry::saved_search(std::string_view name)const{
 for(auto&[n,q]:saved_)if(n==name)return q;return std::nullopt;}
bool Registry::delete_saved_search(std::string_view name){
 size_t n=saved_.size();saved_.erase(std::remove_if(saved_.begin(),saved_.end(),[&](auto&s){return s.first==name;}),saved_.end());
 return saved_.size()!=n;
}
std::vector<std::string> Registry::saved_search_names()const{
 std::vector<std::string>o;for(auto&[n,q]:saved_)o.push_back(n);return o;}
std::string Registry::ai_read()const{
 std::ostringstream o;o<<"sharedepth: "<<profiles_.size()<<" profili share (modello vidshare in memoria, nessuno stream reale), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.purpose<<"/"<<p.policy<<" qualityTarget "<<p.quality_target_pct
  <<"% receivers "<<p.receivers<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string desc=std::string(purpose)+" "+std::string(tags);
 if(energy>=75)desc+=" energia potente";
 else if(energy>0&&energy<=30)desc+=" delicato calmo";
 Profile g=generate(desc,purpose);
 std::string base=g.id;int k=1;
 auto excluded=[&](const Profile&p){std::string sig=p.purpose+"/"+p.policy+"/"+p.scope;
  return std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end();};
 if(excluded(g)){ // variant edit: tighten deterministically, never loosen safety
  g.scope=g.scope=="monitor"?"bidirectional":"monitor";
  g.quality_target_pct=clampi(g.quality_target_pct+10,30,95);
  g.id="share-"+slug(g.purpose+"-"+g.policy+"-tight");base=g.id;}
 while(find(g.id))g.id=base+"-"+std::to_string(++k);
 if(fav_only){bool any=false;for(auto&p:profiles_)if(p.favorite)any=true;
  if(!any){if(err)*err="nessun preferito come riferimento";return std::nullopt;}}
 Proposal pr;pr.profile=g;pr.purpose=std::string(purpose);
 pr.score=stats(g).score/100.0;
 pr.rationale="generato da descrizione '"+desc+"': purpose "+g.purpose+", policy "+g.policy+
  ", scope "+g.scope+", confidenza "+std::to_string(g.confidence_pct)+"%";
 return pr;
}
std::string Registry::preview(const Proposal& p)const{
 auto s=stats(p.profile);auto m=share_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima share "<<p.profile.name<<" ["<<p.profile.purpose<<"/"<<p.profile.policy<<"/"<<p.profile.scope
  <<"] simFrames "<<p.profile.sim_frames<<" endpoints "<<p.profile.endpoints
  <<" coverage "<<m.coverage_pct<<"% framesOk "<<m.frames_ok
  <<" packetsOk "<<m.packets_ok<<" errorPackets "<<m.error_packets
  <<" endpointsUsed "<<m.endpoints_used<<" headroom "<<m.eff_headroom_pct
  <<"% packetsDropped "<<m.packets_dropped<<" negotiationsOk "<<m.negotiations_ok<<"/"<<m.negotiations<<" estMbpsX100 "<<m.est_mbps_x100<<" policy "<<m.transport_name
  <<" checksum "<<m.checksum<<" scope "<<m.scope_kind
  <<" violazioni "<<m.violation_count
  <<" ("<<(m.violations.empty()?"nessuna":m.violations)<<")"
  <<" grade "<<s.grade<<" "<<s.state<<" (registry only, TX OFF)";
 return o.str();
}
bool Registry::apply_proposal(const Proposal& p,std::string* err){
 Profile c=p.profile;c.output_enabled=0;
 if(!validate(c,err))return false;
 if(auto*e=find_mut(c.id)){if(e->locked){if(err)*err="profilo bloccato";return false;}*e=c;}
 else profiles_.push_back(std::move(c));
 log("ai-apply");return true;
}
bool Registry::teach(std::string_view verdict,const Proposal& p,std::string* err){
 std::string sig=p.profile.purpose+"/"+p.profile.policy+"/"+p.profile.scope;
 if(verdict=="reject"){if(std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)==teach_excluded_.end())
   teach_excluded_.push_back(sig);log("teach reject");return true;}
 if(verdict=="accept"){teach_excluded_.erase(std::remove(teach_excluded_.begin(),teach_excluded_.end(),sig),teach_excluded_.end());
  log("teach accept");return true;}
 if(verdict=="edit"){ // teach edit: tighten policy, record as excluded signature variant
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)==teach_excluded_.end())
   teach_excluded_.push_back(sig);log("teach edit");return true;}
 if(err)*err="verdict non valido (accept|reject|edit)";return false;
}
std::string Registry::explain(const Proposal& p)const{
 return "Explain: "+p.rationale+"; score "+std::to_string(p.score)+
  "; modello vidshare in memoria etichettato, strict quality, confirm richiesto, output OFF; apply scrive solo nel registry, probe solo su frame sintetici (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=share_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.error_packets>p->error_cap){if(err)*err="stage rifiutato: pacchetti errore oltre cap";return false;}
 if(m.reorder_receivers>0&&!p->allow_reorder){if(err)*err="stage rifiutato: reorder non consentito";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/quality-target";return false;}
 if(m.coverage_pct<p->quality_target_pct){if(err)*err="stage rifiutato: delivered sotto quality-target";return false;}
 if(p->receivers==0){if(err)*err="stage rifiutato: nessun ricevitore dichiarato";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:share:"+p->id+":scope"+p->scope+":txOff";
 log("stage intent "+std::string(id));return true;
}
bool Registry::request_output(bool on,std::string* err)const{
 if(on){if(err)*err="output ON rifiutata da interlock TX OFF";return false;}return true;
}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,std::string_view tag,bool fav,bool locked)const{
 std::vector<Profile> owned;
 std::vector<const Profile*> shown;
 if(text.empty()&&tag.empty()&&!fav&&!locked&&sort_idx==0&&!desc){
  shown.reserve(profiles_.size());
  for(auto&p:profiles_)shown.push_back(&p);
 }else{owned=search(text,sort_idx,desc,tag,fav,locked);
  shown.reserve(owned.size());
  for(auto&p:owned)shown.push_back(&p);}
 std::string o;o.reserve(shown.size()*512+1024);
 o+="{\"txOff\":true,\"intentOnly\":true,\"count\":";
 o+=std::to_string(profiles_.size());
 o+=",\"shown\":";o+=std::to_string(shown.size());o+=",\"profiles\":[";
 char buf[1024];
 for(size_t i=0;i<shown.size();i++){auto&p=*shown[i];auto s=stats(p);if(i)o+=',';
  o+="{\"id\":\"";json_esc_into(o,p.id);o+="\",\"name\":\"";json_esc_into(o,p.name);
  o+="\",\"purpose\":\"";o+=p.purpose;o+="\",\"policy\":\"";o+=p.policy;
  o+="\",\"scope\":\"";o+=p.scope;o+="\",\"description\":\"";json_esc_into(o,p.description);
  int n=std::snprintf(buf,sizeof(buf),
   "\",\"endpoints\":%d,\"qualityTargetPct\":%d,\"lossTolerancePct\":%d,\"jitterFrames\":%d,"
   "\"confidenceFloorPct\":%d,\"receivers\":%d,\"simFrames\":%d,\"simBudgetMs\":%d,"
   "\"dropBudget\":%d,\"widthPx\":%d,\"reorderSteps\":%d,\"packetCache\":%d,"
   "\"confidencePct\":%d,\"lossCapPct\":%d,\"ttlSeconds\":%d,\"bitratePct\":%d,"
   "\"minHeadroomPct\":%d,\"errorCap\":%d,\"strictQuality\":%d,\"confirmRequired\":%d,"
   "\"allowReorder\":%d,\"heightPx\":%d,\"fps\":%d,\"mtuBytes\":%d,\"alphaRequired\":%d,\"pixelFormat\":%d,\"coveragePct\":%d,\"framesOk\":%d,\"violations\":%d,",
   p.endpoints,p.quality_target_pct,p.loss_tolerance_pct,p.jitter_frames,
   p.confidence_floor_pct,p.receivers,p.sim_frames,p.sim_budget_ms,
   p.drop_budget,p.width_px,p.reorder_steps,p.packet_cache,
   p.confidence_pct,p.loss_cap_pct,p.ttl_seconds,p.bitrate_pct,
   p.min_headroom_pct,p.error_cap,p.strict_quality,p.confirm_required,
   p.allow_reorder,p.height_px,p.fps,p.mtu_bytes,p.alpha_required,p.pixel_format,s.coverage_pct,s.frames_ok,s.violations);
  o.append(buf,(size_t)n);
  o+="\"grade\":\"";o+=s.grade;o+="\",\"state\":\"";o+=s.state;
  n=std::snprintf(buf,sizeof(buf),"\",\"score\":%d,\"warnings\":%d,\"locked\":%s,"
   "\"favorite\":%s,\"note\":\"",s.score,s.warnings,
   p.locked?"true":"false",p.favorite?"true":"false");
  o.append(buf,(size_t)n);json_esc_into(o,p.note);o+="\",\"tags\":[";
  for(size_t j=0;j<p.tags.size();j++){if(j)o+=',';o+='"';json_esc_into(o,p.tags[j]);o+='"';}
  o+="]}";}
 o+="],\"templates\":[";
 for(size_t i=0;i<templates_.size();i++){if(i)o+=',';o+="{\"id\":\"";json_esc_into(o,templates_[i].id);o+="\",\"name\":\"";json_esc_into(o,templates_[i].name);o+="\"}";}
 o+="],\"savedSearches\":[";
 auto names=saved_search_names();
 for(size_t i=0;i<names.size();i++){if(i)o+=',';o+='"';json_esc_into(o,names[i]);o+='"';}
 o+="],\"diagnostics\":[";
 auto diag=diagnostics();
 for(size_t i=0;i<diag.size();i++){if(i)o+=',';o+='"';json_esc_into(o,diag[i]);o+='"';}
 o+="],\"audit\":[";
 size_t from=audit_.size()>12?audit_.size()-12:0;
 for(size_t i=from;i<audit_.size();i++){if(i>from)o+=',';o+='"';json_esc_into(o,audit_[i]);o+='"';}
 o+="],\"staged\":\"";json_esc_into(o,staged_);o+="\"}";
 return o;
}
} // namespace lumen::sharedepth

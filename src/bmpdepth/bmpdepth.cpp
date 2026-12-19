#include "lumen/bmpdepth/bmpdepth.hpp"
#include "lumen/fx3/fx3.hpp"
#include "lumen/fx5/fx5.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <charconv>
#include <functional>
#include <initializer_list>
#include <set>
#include <sstream>
#include <unordered_map>
#include <array>
#include <cstdint>
#include <map>
namespace lumen::bmpdepth {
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
bool mode_ok_fn(std::string_view k){return k=="gradient"||k=="checker"||k=="bars"||k=="radial"||k=="plasma"||k=="noise"||k=="text"||k=="rings"||k=="chase"||k=="starfield"||k=="countdown"||k=="frame"||k=="cross";}
bool policy_ok(std::string_view k){return k=="rgb"||k=="rgbw"||k=="luminance"||k=="palette"||k=="alpha"||k=="hue";}
std::uint64_t fnv(std::string_view s,std::uint64_t h=1469598103934665603ULL){
 for(unsigned char c:s){h^=c;h*=1099511628211ULL;}return h;}
std::string hex64(std::uint64_t h){char b[17];
 std::snprintf(b,sizeof b,"%016llx",(unsigned long long)h);return b;}
const int kAddressCap[]={4,6,8,12,16,24,32,48};
bool address_ok(int r){for(int v:kAddressCap)if(v==r)return true;return false;}
int snap_address(int r,int steps){int i=4;for(int k=0;k<8;k++)if(kAddressCap[k]==r)i=k;
 return kAddressCap[std::clamp(i+steps,0,7)];}
std::string line_of(const Profile&x){std::string o;o.reserve(160+x.text_content.size());
 o+="profile ";esc_into(o,x.id);o+=' ';esc_into(o,x.name);o+=' ';
 esc_into(o,x.mode);o+=' ';esc_into(o,x.policy);
 auto num=[&](int v){o+=' ';o+=std::to_string(v);};
 num(x.grid_cols);num(x.grid_rows);num(x.width_px);num(x.height_px);
 num(x.frames);num(x.palette_colors);num(x.fps);
 num(x.cells);num(x.threshold_pct);num(x.opacity_pct);
 num(x.contrast_pct);num(x.bilinear_flag);num(x.tile_flag);
 num(x.animate_flag);num(x.output_enabled);
 num(x.locked?1:0);num(x.favorite?1:0);
 o+=' ';esc_into(o,tags_str(x));o+=' ';esc_into(o,x.note);
 o+=' ';esc_into(o,x.text_content);
 num(x.seed);num(x.brightness_pct);num(x.gamma_pct);num(x.zoom_pct);num(x.rotation_deg);num(x.scroll_pct);num(x.hue_deg);num(x.wrap_mode);num(x.dither_flag);return o;}
bool parse_line(const std::vector<std::string_view>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:23u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.mode=unesc(t[i++]);
 if(v1){x.grid_cols=stoi_sv(t[i++]);x.grid_rows=stoi_sv(t[i++]);
  x.width_px=stoi_sv(t[i++]);x.height_px=stoi_sv(t[i++]);return true;}
 x.policy=unesc(t[i++]);x.grid_cols=stoi_sv(t[i++]);
 x.grid_rows=stoi_sv(t[i++]);x.width_px=stoi_sv(t[i++]);
 x.height_px=stoi_sv(t[i++]);x.frames=stoi_sv(t[i++]);
 x.palette_colors=stoi_sv(t[i++]);x.fps=stoi_sv(t[i++]);
 x.cells=stoi_sv(t[i++]);x.threshold_pct=stoi_sv(t[i++]);
 x.opacity_pct=stoi_sv(t[i++]);x.contrast_pct=stoi_sv(t[i++]);
 x.bilinear_flag=stoi_sv(t[i++]);x.tile_flag=stoi_sv(t[i++]);
 x.animate_flag=stoi_sv(t[i++]);x.output_enabled=stoi_sv(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);if(i<t.size())x.text_content=unesc(t[i++]);
 if(i<t.size())x.seed=stoi_sv(t[i++]);
 if(i<t.size())x.brightness_pct=stoi_sv(t[i++]);
 if(i<t.size())x.gamma_pct=stoi_sv(t[i++]);
 if(i<t.size())x.zoom_pct=stoi_sv(t[i++]);
 if(i<t.size())x.rotation_deg=stoi_sv(t[i++]);
 if(i<t.size())x.scroll_pct=stoi_sv(t[i++]);
 if(i<t.size())x.hue_deg=stoi_sv(t[i++]);
 if(i<t.size())x.wrap_mode=stoi_sv(t[i++]);
 if(i<t.size())x.dither_flag=stoi_sv(t[i++]);
 return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.mode+"|"+x.policy
 +"|"+std::to_string(x.grid_cols)+"|"+std::to_string(x.grid_rows)
 +"|"+std::to_string(x.width_px)+"|"+std::to_string(x.height_px)
 +"|"+std::to_string(x.animate_flag)+"|"+std::to_string(x.seed)+"|"+std::to_string(x.hue_deg)+"|"+std::to_string(x.brightness_pct)+"|"+x.text_content;}
} // namespace
Stats stats(const Profile&x){
 static std::unordered_map<std::string,Stats> cache;
 std::string key=x.mode+"|"+x.policy+"|"+std::to_string(x.grid_cols)
  +"|"+std::to_string(x.grid_rows)+"|"+std::to_string(x.width_px)
  +"|"+std::to_string(x.height_px)+"|"+std::to_string(x.frames)
  +"|"+std::to_string(x.palette_colors)+"|"+std::to_string(x.fps)
  +"|"+std::to_string(x.cells)+"|"+std::to_string(x.threshold_pct)
  +"|"+std::to_string(x.opacity_pct)+"|"+std::to_string(x.contrast_pct)
  +"|"+std::to_string(x.bilinear_flag)+"|"+std::to_string(x.tile_flag)
  +"|"+std::to_string(x.animate_flag)
  +"|"+std::to_string((x.mode=="noise"||x.mode=="starfield")?x.seed:0)
  +"|"+std::to_string(x.brightness_pct)+"|"+std::to_string(x.gamma_pct)
  +"|"+std::to_string(x.zoom_pct)+"|"+std::to_string(x.rotation_deg)
  +"|"+std::to_string(x.scroll_pct)+"|"+std::to_string(x.hue_deg)
  +"|"+std::to_string(x.wrap_mode)+"|"+std::to_string(x.dither_flag)
  +"|"+std::to_string(x.output_enabled)
  +"|"+(x.mode=="text"?x.text_content:std::string());
 auto hit=cache.find(key);if(hit!=cache.end())return hit->second;
 Stats st;st.active=x.policy;st.text_bytes=int(x.text_content.size());
 st.awaiting_frames=x.animate_flag!=0&&x.frames<=1;
 // Real raster derivation (fx3 generators + fx5 clip/analyze/
 // dither/sampleArea/text). Registry only: nothing applied.
 int W=std::clamp(x.width_px,8,256),H=std::clamp(x.height_px,8,128);
 int fr=std::clamp(x.frames,1,64),cells=std::clamp(x.cells,1,32);
 fx3::Rgba base=fx3::hsvToRgb({double(((x.hue_deg%360)+360)%360),0.85,1.0});
 fx3::Palette pal({{0,{0,0,0,1}},{0.55,base},{1,{1,1,1,1}}});
 std::optional<fx5::BitmapClip> clip;
 if(x.mode=="rings")clip=fx5::BitmapClip::expandingRings(W,H,fr,pal);
 else if(x.mode=="chase")clip=fx5::BitmapClip::chaseBlocks(W,H,fr,cells,base);
 else if(x.mode=="starfield")clip=fx5::BitmapClip::starfield(W,H,fr,cells*8,std::uint32_t(x.seed+1),base);
 else if(x.mode=="countdown")clip=fx5::BitmapClip::countdown(std::min(fr,20),W,H,base);
 auto render=[&](double phase)->fx3::Bitmap{
  fx3::Bitmap b;
  if(x.mode=="gradient")b=fx3::Bitmap::gradient(W,H,{0,0,0,1},base,x.rotation_deg);
  else if(x.mode=="checker")b=fx3::Bitmap::checker(W,H,cells,std::max(1,cells*H/W),base,{0,0,0,1});
  else if(x.mode=="bars")b=fx3::Bitmap::bars(W,H,cells,true,pal);
  else if(x.mode=="radial")b=fx3::Bitmap::radial(W,H,pal,x.tile_flag!=0,cells);
  else if(x.mode=="noise")b=fx3::Bitmap::noise(W,H,std::uint32_t(x.seed+1),true);
  else if(x.mode=="text"){
   std::string t=x.text_content.empty()?"LUMEN":x.text_content;
   b=fx5::textBitmap(t,base,{0,0,0,1},2).resized(W,H,
     x.bilinear_flag?fx3::SampleMode::Bilinear:fx3::SampleMode::Nearest);}
  else if(x.mode=="frame")b=fx3::Bitmap::frame(W,H,std::max(1,cells/2),base);
  else if(x.mode=="cross")b=fx3::Bitmap::cross(W,H,std::max(1,cells/2),base);
  else if(x.mode=="rings")b=clip->materialize(phase);
  else if(x.mode=="chase")b=clip->materialize(phase);
  else if(x.mode=="starfield")b=clip->materialize(phase);
  else if(x.mode=="countdown")b=clip->materialize(phase);
  else if(x.mode=="plasma"){b=fx3::Bitmap::plasma(W,H,1.0+cells/4.0,pal);
   if(phase>0)fx5::hueRotate(b,phase*60.0);}
  else b=clip->materialize(phase);
  if(!b.valid())b=fx3::Bitmap(W,H);
  if(x.tile_flag&&x.mode!="radial")b=fx5::kaleidoscope(b,4);
  b.adjust((x.brightness_pct-100)/200.0,x.contrast_pct/100.0,x.gamma_pct/100.0);
  if(x.dither_flag)b=fx5::dithered(b,x.threshold_pct/100.0);
  if(phase>0&&x.scroll_pct!=0){int sh=int(std::lround(
    x.scroll_pct/100.0*W*phase));fx3::Bitmap o(W,H);
   for(int yy=0;yy<H;yy++)for(int xx=0;xx<W;xx++)
    o.set(xx,yy,b.get(((xx-sh)%W+W)%W,yy));b=o;}
  return b;};
 fx3::Bitmap bmp=render(0.0);
 auto an=fx5::analyze(bmp,x.threshold_pct/100.0);
 st.pixels=W*H;st.coverage_pct=int(std::lround(an.coverage*100));
 st.coverage_x1000=int(std::lround(an.coverage*1000));
 st.mean_lum_x1000=int(std::lround(an.meanLuminance*1000));
 st.contrast_x100=int(std::lround((an.maxLuminance-an.minLuminance)*100));
 st.lit_pixels=int(std::lround(an.coverage*st.pixels));
 st.clipped_pixels=0;std::set<int> uniq;
 for(auto&p:bmp.pixels()){
  if(p.r>=0.999||p.g>=0.999||p.b>=0.999)st.clipped_pixels++;
  uniq.insert((int(p.r*15)<<8)|(int(p.g*15)<<4)|int(p.b*15));}
 st.unique_colors=int(uniq.size());
 st.color_count=int(an.dominant.size());
 st.frames_rendered=x.animate_flag?fr:1;
 // frame-to-frame luminance delta (photosafety flash measure)
 double delta=0;
 if(x.animate_flag&&fr>1){
  auto nxt=render(1.0/std::max(1,x.fps));double acc=0;
  auto p0=bmp.pixels(),p1=nxt.pixels();
  for(size_t i=0;i<p0.size()&&i<p1.size();i++)
   acc+=std::abs(p1[i].luminance()-p0[i].luminance());
  delta=p0.empty()?0:acc/double(p0.size());}
 st.flash_conflicts=(x.animate_flag&&x.fps>3&&delta>0.10)?1:0;
 st.flash_alarm=st.flash_conflicts>0||(x.animate_flag&&x.fps>30&&delta>0.05);
 // fixture-grid mapping sample (sampleArea footprint, wrap/zoom/scroll)
 fx3::WrapMode wrap=x.wrap_mode==0?fx3::WrapMode::Clamp
   :x.wrap_mode==2?fx3::WrapMode::Mirror
   :x.wrap_mode==3?fx3::WrapMode::Transparent:fx3::WrapMode::Wrap;
 int cols=std::clamp(x.grid_cols,1,64),rows=std::clamp(x.grid_rows,1,48);
 double dim_sum=0;int lit=0;
 for(int r=0;r<rows;r++)for(int c=0;c<cols;c++){
  double u=(c+0.5)/cols,v=(r+0.5)/rows;
  u=0.5+(u-0.5)*100.0/std::max(25,x.zoom_pct)+x.scroll_pct/200.0;
  v=0.5+(v-0.5)*100.0/std::max(25,x.zoom_pct);
  auto px=fx5::sampleArea(bmp,u,v,0.5/cols,0.5/rows,3,wrap);
  double dim=0;
  if(x.policy=="luminance")dim=px.luminance()*px.a;
  else if(x.policy=="alpha")dim=px.a*(px.luminance()>0.02?1:0);
  else if(x.policy=="rgbw")dim=std::max({px.r,px.g,px.b})*px.a;
  else if(x.policy=="palette")dim=pal.sample(px.luminance()).luminance()*px.a;
  else if(x.policy=="hue")dim=fx3::rgbToHsv(px).v*px.a;
  else dim=std::max({px.r,px.g,px.b})*px.a;
  dim*=x.opacity_pct/100.0;dim_sum+=dim;if(dim>0.08)lit++;}
 st.grid_fixtures=cols*rows;st.lit_fixtures=lit;
 st.mean_dimmer_x1000=st.grid_fixtures?int(std::lround(1000*dim_sum/st.grid_fixtures)):0;
 st.render_errors=(x.mode=="text"&&x.text_content.empty())?1:0;
 st.text_blocked=st.render_errors>0;
 st.incomplete=st.coverage_pct<3||lit==0;
 st.dither_applied=x.dither_flag!=0;
 st.palette_state=st.unique_colors>=32?"rich":st.unique_colors>=8?"graded":"flat";
 st.render_state=st.flash_alarm?"flash-alarm":st.incomplete?"near-black":"clean";
 st.caps_ok=st.unique_colors<=x.palette_colors*16&&!st.awaiting_frames
   &&st.render_errors==0;
 st.budget_pct=int(std::clamp(std::lround(100.0*st.pixels/(256.0*128.0)),0L,100L));
 st.est_render_us=int(std::lround(st.pixels*0.02*st.frames_rendered
   +st.grid_fixtures*0.05));
 st.load_pct=std::clamp(st.budget_pct/2+(st.est_render_us>10000?25:0)
   +(x.fps>30?15:0),0,100);
 st.degraded=st.flash_alarm||st.incomplete||!st.caps_ok||st.awaiting_frames
   ||st.coverage_pct>92;
 st.valid=st.mode_ok=mode_ok_fn(x.mode)&&policy_ok(x.policy)
   &&st.render_errors==0&&!st.awaiting_frames&&st.pixels>0;
 st.safety_ok=st.valid&&x.output_enabled==0&&!st.flash_alarm
   &&x.opacity_pct>0&&lit>0&&st.coverage_pct>=3&&st.coverage_pct<=95;
 st.state=st.text_blocked?"text-blocked":st.awaiting_frames?"awaiting-frames"
   :st.flash_alarm?"flash-alarm":st.incomplete?"incomplete"
   :st.degraded?"degraded":"ready";
 st.code=st.text_blocked?"no-text":st.awaiting_frames?"no-frames"
   :st.flash_alarm?"flash-cap":st.degraded?"quality-caps":"registry-only";
 st.warnings=st.render_errors+st.flash_conflicts;
 if(st.degraded)st.warnings++;
 if(st.coverage_pct>92)st.warnings++;
 if(st.coverage_pct<3)st.warnings++;
 if(x.opacity_pct<25)st.warnings++;
 if(x.fps>30)st.warnings++;
 if(st.est_render_us>10000)st.warnings++;
 if(!st.safety_ok)st.warnings++;
 double sc=100;
 if(st.text_blocked)sc-=45;
 if(st.awaiting_frames)sc-=35;
 if(st.flash_alarm)sc-=35;
 if(st.incomplete)sc-=20;
 if(st.degraded)sc-=8;
 if(st.coverage_pct>92)sc-=8;
 if(!st.safety_ok)sc-=15;
 sc-=std::min(15,st.warnings*2);
 st.score=int(std::clamp(std::lround(sc),0L,100L));
 st.grade=st.score>=90?"A":st.score>=75?"B":st.score>=60?"C":st.score>=40?"D":"F";
 std::uint64_t rh=fnv(key+"|"+std::to_string(st.lit_fixtures)
  +"|"+std::to_string(st.mean_lum_x1000));
 for(auto&p:bmp.pixels()){rh^=std::uint64_t(p.r*255);rh*=1099511628211ULL;
  rh^=std::uint64_t(p.g*255);rh*=1099511628211ULL;
  rh^=std::uint64_t(p.b*255);rh*=1099511628211ULL;}
 st.raster_hash=hex64(rh);
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,st);return st;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!mode_ok_fn(x.mode))return fail(e,"generator sconosciuto (gradient/checker/bars/radial/plasma/noise/text/rings/chase/starfield/countdown/frame/cross)");
 if(!policy_ok(x.policy))return fail(e,"mapping sconosciuto (rgb/rgbw/luminance/palette/alpha/hue)");
 if(x.grid_cols<4||x.grid_cols>64)return fail(e,"grid cols fuori range 4..64");
 if(!address_ok(x.grid_rows))return fail(e,"grid rows fuori set dichiarato (4,6,8,12,16,24,32,48)");
 if(x.width_px<8||x.width_px>256)return fail(e,"width fuori range 8..256 px");
 if(x.height_px<8||x.height_px>128)return fail(e,"height fuori range 8..128 px");
 if(x.frames<1||x.frames>64)return fail(e,"frames fuori range 1..64");
 if(x.palette_colors<2||x.palette_colors>64||(x.palette_colors&(x.palette_colors-1))!=0)
  return fail(e,"palette colors fuori range 2..64 o non potenza di due");
 if(x.fps<1||x.fps>60)return fail(e,"fps fuori range 1..60");
 if(x.cells<1||x.cells>32)return fail(e,"cells fuori range 1..32");
 if(x.threshold_pct<0||x.threshold_pct>95)return fail(e,"threshold fuori range 0..95");
 if(x.opacity_pct<0||x.opacity_pct>100)return fail(e,"opacity fuori range 0..100");
 if(x.contrast_pct<0||x.contrast_pct>200)return fail(e,"contrast fuori range 0..200");
 if(x.brightness_pct<0||x.brightness_pct>200)return fail(e,"brightness fuori range 0..200");
 if(x.gamma_pct<20||x.gamma_pct>300)return fail(e,"gamma fuori range 20..300");
 if(x.zoom_pct<25||x.zoom_pct>400)return fail(e,"zoom fuori range 25..400");
 if(x.rotation_deg<-180||x.rotation_deg>180)return fail(e,"rotation fuori range -180..180");
 if(x.scroll_pct<-200||x.scroll_pct>200)return fail(e,"scroll fuori range -200..200");
 if(x.hue_deg<0||x.hue_deg>359)return fail(e,"hue fuori range 0..359");
 if(x.wrap_mode<0||x.wrap_mode>3)return fail(e,"wrap fuori range 0..3");
 if(x.seed<0||x.seed>99999)return fail(e,"seed fuori range 0..99999");
 if(x.text_content.size()>256)return fail(e,"testo oltre 256 caratteri nel modello registry");
 if((x.bilinear_flag!=0&&x.bilinear_flag!=1)||(x.tile_flag!=0&&x.tile_flag!=1)
    ||(x.animate_flag!=0&&x.animate_flag!=1)||(x.dither_flag!=0&&x.dither_flag!=1))
  return fail(e,"flag bilinear/tile/animate/dither devono essere 0|1");
 if(x.animate_flag==1&&x.frames<=1)
  return fail(e,"animate richiede frames>1 nel modello registry");
 if(x.mode=="text"&&x.text_content.empty())
  return fail(e,"generator text richiede testo nel modello registry");
 if(x.mode=="countdown"&&x.frames>20)
  return fail(e,"countdown: frames max 20 nel modello registry");
 if(x.output_enabled!=0)
  return fail(e,"output_enabled deve restare 0 (TX OFF interlock)");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="bmp-plasma-wash";a.name="Plasma wash matrice";
 a.mode="plasma";a.policy="rgb";a.grid_cols=32;a.grid_rows=16;
 a.width_px=64;a.height_px=32;a.frames=16;a.palette_colors=16;
 a.fps=12;a.cells=8;a.threshold_pct=35;a.opacity_pct=100;
 a.contrast_pct=100;a.hue_deg=210;a.seed=7;a.favorite=true;
 a.tags={"plasma","wash"};a.note="seed demo, raster fx3/fx5 reale, niente apply su ShowEngine";
 Profile b;b.id="bmp-text-ledbar";b.name="Testo LED bar";
 b.mode="text";b.policy="luminance";b.grid_cols=48;b.grid_rows=8;
 b.width_px=128;b.height_px=16;b.frames=1;b.animate_flag=0;
 b.palette_colors=4;b.fps=6;b.cells=4;b.threshold_pct=20;
 b.opacity_pct=100;b.contrast_pct=110;b.hue_deg=35;b.seed=13;
 b.text_content="LUMEN LIVE";b.tags={"text","ledbar"};
 b.note="testo 5x7 fx5 reale campionato su griglia fixture";
 Profile c;c.id="bmp-checker-club";c.name="Checker club flash";
 c.mode="checker";c.policy="rgbw";c.grid_cols=16;c.grid_rows=12;
 c.width_px=64;c.height_px=48;c.frames=8;c.palette_colors=4;
 c.fps=24;c.cells=8;c.threshold_pct=10;c.opacity_pct=100;
 c.contrast_pct=180;c.hue_deg=300;c.seed=11;c.scroll_pct=200;
 c.tags={"club","checker"};c.note="scroll rapido: verificare flash gate prima dello stage";
 profiles_={a,b,c};
 Profile tt=a;tt.id="tpl-plasma";tt.name="Plasma matrice";templates_.push_back(tt);
 tt=b;tt.id="tpl-text";tt.name="Testo LED";templates_.push_back(tt);
 tt=c;tt.id="tpl-checker";tt.name="Checker club";templates_.push_back(tt);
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
  else if(op=="gridcols")delta(q->grid_cols,4,64);
  else if(op=="gridrows"){int old=q->grid_rows;
      int v=snap_address(old,num);q->grid_rows=v;
      ok=v!=old&&validate(*q);if(!ok)q->grid_rows=old;}
  else if(op=="width")delta(q->width_px,8,256);
  else if(op=="height")delta(q->height_px,8,128);
  else if(op=="frames")delta(q->frames,1,64);
  else if(op=="palette"){int old=q->palette_colors;int v=old;for(int k=0;k<num;k++)v*=2;for(int k=0;k<-num;k++)v/=2;v=std::clamp(v,2,64);q->palette_colors=v;ok=v!=old&&validate(*q);if(!ok)q->palette_colors=old;}
  else if(op=="fps")delta(q->fps,1,60);
  else if(op=="cells")delta(q->cells,1,32);
  else if(op=="threshold")delta(q->threshold_pct,0,95);
  else if(op=="opacity")delta(q->opacity_pct,0,100);
  else if(op=="seed")delta(q->seed,0,99999);
  else if(op=="contrast")delta(q->contrast_pct,0,200);
  else if(op=="brightness")delta(q->brightness_pct,0,200);
  else if(op=="gamma")delta(q->gamma_pct,20,300);
  else if(op=="zoom")delta(q->zoom_pct,25,400);
  else if(op=="rotation")delta(q->rotation_deg,-180,180);
  else if(op=="scroll")delta(q->scroll_pct,-200,200);
  else if(op=="hue")delta(q->hue_deg,0,359);
  else if(op=="wrap")delta(q->wrap_mode,0,3);
  else if(op=="dither")delta(q->dither_flag,0,1);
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
     &&!has(x.text_content,needle))continue;
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){double k=0;
   switch(sort_idx){case 1:k=o[i].grid_cols;break;
    case 2:k=double(o[i].width_px)*o[i].height_px;break;
    case 3:k=stats(o[i]).score;break;case 4:k=o[i].grid_rows;break;
    case 5:k=stats(o[i]).est_render_us;break;default:k=0;}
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
  if(s.text_blocked)o.push_back(x.id+": generator text senza testo (intent bloccato)");
  if(s.awaiting_frames)o.push_back(x.id+": animate con frames<=1 (awaiting-frames)");
  if(s.flash_alarm)o.push_back(x.id+": flash gate fotosicurezza (delta luminanza/frame oltre cap a fps>3)");
  if(s.degraded)o.push_back(x.id+": bitmap degradato (flash/incomplete/caps/coverage)");
  if(s.coverage_pct>92)o.push_back(x.id+": coverage >92% (quasi tutto acceso)");
  if(s.coverage_pct<3)o.push_back(x.id+": coverage <3% (quasi nero)");
  if(s.incomplete)o.push_back(x.id+": incomplete (nessuna fixture lit sulla griglia)");
  if(x.opacity_pct<25)o.push_back(x.id+": opacity <25%");
  if(x.fps>30)o.push_back(x.id+": fps >30 (verificare flash gate)");
  if(x.contrast_pct>160)o.push_back(x.id+": contrast >160% (clipping probabile)");
  if(s.clipped_pixels>s.pixels/2)o.push_back(x.id+": oltre meta pixel in clipping");
  if(x.grid_cols*x.grid_rows>1024)o.push_back(x.id+": griglia >1024 fixture (costo sampling)");
  if(s.unique_colors<4&&x.policy=="rgb")o.push_back(x.id+": colori unici <4 per mapping rgb");
  if(!s.safety_ok)o.push_back(x.id+": safety gate bitmap non verificato");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");
  if(!combos.insert(x.mode+"/"+x.policy+"/"+std::to_string(x.grid_cols)).second)
   o.push_back(x.id+": combo generator/mapping/grid duplicata nel registry");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::string o;
 o.reserve(128+profiles_.size()*160);
 if(fmt==1)o+="id,name,mode,policy,grid_cols,grid_rows,width_px,height_px,frames,palette_colors,state,active,pixels,degraded,awaiting_frames,mode_ok,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o+="| id | name | mode | grid_cols | state | grade |\n|---|---|---|---|---|---|\n";
 else o+="BMPDEPTH REPORT (registry, intent only, raster fx3/fx5 reale campionato su griglia fixture, hash raster, no output, TX OFF)\n";
 for(auto&x:profiles_){auto st=stats(x);
  if(fmt==1){o+=x.id;o+=',';o+=x.name;o+=',';o+=x.mode;o+=',';
   o+=x.policy;
   auto num=[&](int v){o+=',';o+=std::to_string(v);};
   num(x.grid_cols);num(x.grid_rows);num(x.width_px);num(x.height_px);
   num(x.frames);num(x.palette_colors);
   o+=',';o+=st.state;o+=',';o+=st.active;
   num(st.pixels);num(st.degraded?1:0);num(st.awaiting_frames?1:0);
   num(st.mode_ok?1:0);num(st.score);
   o+=',';o+=st.grade;num(x.locked?1:0);num(x.favorite?1:0);
   o+=',';o+=tags_str(x);o+='\n';}
  else if(fmt==2){o+="| ";o+=x.id;o+=" | ";o+=x.name;o+=" | ";o+=x.mode;
   o+=" | ";o+=std::to_string(x.grid_cols);o+=" | ";o+=st.state;
   o+=" | ";o+=st.grade;o+=" |\n";}
  else{o+=x.id;o+=' ';o+=x.name;o+=" mode=";o+=x.mode;
   o+=" policy=";o+=x.policy;
   o+=" gridcols=";o+=std::to_string(x.grid_cols);
   o+=" gridrows=";o+=std::to_string(x.grid_rows);
   o+=" width=";o+=std::to_string(x.width_px);
   o+=" height=";o+=std::to_string(x.height_px);
   o+=" frames=";o+=std::to_string(x.frames);
   o+=" palette=";o+=std::to_string(x.palette_colors);
   o+=" state=";o+=st.state;o+=" active=";o+=st.active;
   o+=" pixels=";o+=std::to_string(st.pixels);
   o+=" degraded=";o+=std::to_string(st.degraded?1:0);
   o+=" awaitingFrames=";o+=std::to_string(st.awaiting_frames?1:0);
   o+=" modeOk=";o+=std::to_string(st.mode_ok?1:0);
   o+=" meanDimmer=";o+=std::to_string(st.mean_dimmer_x1000);
   o+=" coverage=";o+=std::to_string(st.coverage_x1000);
   o+=" rasterHash=";o+=st.raster_hash;
   o+=" score=";o+=std::to_string(st.score);o+=st.grade;
   if(x.locked)o+=" locked";
   if(st.flash_alarm)o+=" FLASH-ALARM";
   o+='\n';}}
 return o;}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-BMPDEPTH-2\n";
 o<<"safety txOff=1 intentOnly=1 registryOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-BMPDEPTH-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split_sv(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-BMPDEPTH-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-BMPDEPTH-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-BMPDEPTH-2"))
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
  o<<"\n"<<x.id<<" mode "<<x.mode<<" gridcols="<<x.grid_cols
   <<" state "<<s.state<<" policy "<<s.active
   <<" pixels "<<s.pixels<<" meanDimmer "<<s.mean_dimmer_x1000
    <<" coverage "<<s.coverage_x1000<<" hash "<<s.raster_hash
   <<" degraded "<<(s.degraded?1:0)
   <<" grade "<<s.grade<<(s.text_blocked?" text_blocked":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*mode,*policy;int cols,rows,w,h,frames,palette,fps,cells,hue;};
 static const Base bases[]={
  {"plasma","plasma","rgb",32,16,64,32,16,16,12,8,210},
  {"text","text","luminance",48,8,128,16,1,4,6,4,35},
  {"checker","checker","rgbw",16,12,64,48,8,4,6,8,300},
  {"gradient","gradient","palette",32,16,64,32,1,16,6,8,160},
  {"rings","rings","rgb",24,24,64,64,16,16,12,6,280},
  {"chase","chase","rgb",32,8,64,16,16,8,12,8,20},
  {"starfield","starfield","luminance",32,16,64,32,16,8,10,8,220},
  {"custom","plasma","rgb",32,16,64,32,16,16,12,8,210}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" bitmap";x.mode=bs->mode;x.policy=bs->policy;
  x.grid_cols=bs->cols;x.grid_rows=bs->rows;x.width_px=bs->w;x.height_px=bs->h;
  x.frames=bs->frames;x.palette_colors=bs->palette;
  x.fps=std::clamp(bs->fps+energy/25,1,30);x.cells=bs->cells;
  x.hue_deg=(bs->hue+variant*24)%360;x.seed=7+variant;
  x.animate_flag=x.frames>1?1:0;x.opacity_pct=100;x.contrast_pct=100;
  x.text_content=x.mode=="text"?"LUMEN":"";
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.note="proposta AI deterministica, raster misurato fx3/fx5 da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&tg:x.tags)if(std::find(q.tags.begin(),q.tags.end(),tg)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto st=stats(x);
  if(st.flash_alarm)score-=40;
  if(st.degraded)score-=15;
  if(!st.safety_ok)score-=30;
  score+=(st.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "generator/mapping scopo + tag preferiti + coverage/flash/score raster misurati"};have=true;}}
  if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::optional<Proposal> Registry::generate(std::string_view description,
    std::string* err)const{
 std::string d=lower(std::string(description));
 if(d.empty()){if(err)*err="descrizione vuota";return std::nullopt;}
 Profile x;x.id="ai-generated";int k=2;
 while(find(x.id))x.id="ai-generated"+std::to_string(k++);
 x.name="AI generato da descrizione";
 auto hasw=[&](std::initializer_list<const char*> ws){
  for(auto w:ws)if(d.find(w)!=std::string::npos)return true;return false;};
 if(hasw({"testo","text","scritta","parola"})){x.mode="text";x.policy="luminance";
  x.text_content="LUMEN";x.frames=1;x.animate_flag=0;x.grid_cols=48;x.grid_rows=8;
  x.width_px=128;x.height_px=16;
  auto q1=description.find('"');auto q2=description.rfind('"');
  if(q1!=std::string_view::npos&&q2>q1)
   x.text_content=std::string(description.substr(q1+1,q2-q1-1));}
 else if(hasw({"scacchi","checker","quadri"}))x.mode="checker";
 else if(hasw({"barre","bars","strisce"}))x.mode="bars";
 else if(hasw({"anelli","rings","cerchi"}))x.mode="rings";
 else if(hasw({"inseguimento","chase","corsa"}))x.mode="chase";
 else if(hasw({"stelle","starfield","star"}))x.mode="starfield";
 else if(hasw({"conto","countdown"})){x.mode="countdown";x.frames=10;}
 else if(hasw({"gradiente","gradient","sfumatura"})){x.mode="gradient";x.frames=1;x.animate_flag=0;}
 else if(hasw({"rumore","noise"}))x.mode="noise";
 else if(hasw({"radiale","radial"}))x.mode="radial";
 else x.mode="plasma";
 struct Col{const char*it;const char*en;int hue;};
 static const Col cols[]={{"rosso","red",0},{"arancio","orange",30},
  {"giallo","yellow",55},{"verde","green",130},{"ciano","cyan",185},
  {"blu","blue",225},{"viola","violet",275},{"magenta","magenta",315},
  {"rosa","pink",335},{"bianco","white",210}};
 for(auto&c:cols)if(d.find(c.it)!=std::string::npos||d.find(c.en)!=std::string::npos)x.hue_deg=c.hue;
 if(hasw({"lento","lenta","slow","calmo"}))x.fps=6;
 if(hasw({"veloce","fast","energia","energy"}))x.fps=20;
 if(hasw({"strobe","flash","lampeggio"}))x.fps=3;  // photosafety cap
 if(hasw({"grande","large","matrice grande"})){x.grid_cols=48;x.grid_rows=24;}
 if(hasw({"piccola","small"})){x.grid_cols=16;x.grid_rows=8;}
 if(hasw({"dither"}))x.dither_flag=1;
 if(hasw({"caleidoscopio","kaleidoscope"}))x.tile_flag=1;
 x.note="generato da descrizione IT/EN deterministica, raster misurato";
 if(!validate(x,err))return std::nullopt;
 auto st=stats(x);
 Proposal p;p.profile=x;p.purpose="generate";
 p.score=st.score;p.rationale="descrizione IT/EN -> generator/hue/fps (strobe cappato 3Hz) + score raster misurato fx3/fx5";
 return p;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.text_blocked?" text_blocked":"")
  <<" mode "<<p.profile.mode<<" gridcols="<<p.profile.grid_cols
  <<" state "<<s.state<<" policy "<<s.active
  <<" pixels "<<s.pixels<<" meanDimmer "<<s.mean_dimmer_x1000
    <<" coverage "<<s.coverage_x1000<<" hash "<<s.raster_hash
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
  <<" envelope=grid 4..64 x snap rows, raster 8..256x8..128, frames 1..64, fps 1..60 con flash gate fotosicurezza misurato, "
    "raster fx3/fx5 reale (generators/BitmapClip/analyze/dither/sampleArea) campionato su griglia fixture con coverage/dimmer/hash, "
    "registry only (nessun file immagine letto, niente apply su ShowEngine, cap sicurezza mai allentati), "
    "intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(s.text_blocked)return fail(e,"generator text senza testo: intent rifiutato");
 if(s.awaiting_frames)return fail(e,"animate con frames<=1: intent rifiutato");
 if(s.flash_alarm)return fail(e,"flash gate fotosicurezza: intent rifiutato, riduci fps/contrasto/scroll");
 if(q->opacity_pct<10)return fail(e,"opacity <10%: intent rifiutato");
 if(s.incomplete)return fail(e,"bitmap incomplete (quasi nero): stage intent rifiutato");
 if(s.coverage_pct>95)return fail(e,"coverage >95%: intent rifiutato");
 if(!s.safety_ok)return fail(e,"safety gate bitmap non verificato: intent rifiutato");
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
  o+=",\"gridCols\":";num(x.grid_cols);
  o+=",\"gridRows\":";num(x.grid_rows);
  o+=",\"widthPx\":";num(x.width_px);
  o+=",\"heightPx\":";num(x.height_px);
  o+=",\"frames\":";num(x.frames);
  o+=",\"paletteColors\":";num(x.palette_colors);
  o+=",\"fps\":";num(x.fps);
  o+=",\"cells\":";num(x.cells);
  o+=",\"thresholdPct\":";num(x.threshold_pct);
  o+=",\"opacityPct\":";num(x.opacity_pct);
  o+=",\"contrastPct\":";num(x.contrast_pct);
  o+=",\"bilinearFlag\":";num(x.bilinear_flag);
  o+=",\"tileFlag\":";num(x.tile_flag);
  o+=",\"animateFlag\":";num(x.animate_flag);
  o+=",\"seed\":";num(x.seed);
  o+=",\"brightnessPct\":";num(x.brightness_pct);o+=",\"gammaPct\":";num(x.gamma_pct);o+=",\"zoomPct\":";num(x.zoom_pct);o+=",\"rotationDeg\":";num(x.rotation_deg);o+=",\"scrollPct\":";num(x.scroll_pct);o+=",\"hueDeg\":";num(x.hue_deg);o+=",\"wrapMode\":";num(x.wrap_mode);o+=",\"ditherFlag\":";num(x.dither_flag);o+=",\"outputEnabled\":";num(x.output_enabled);
  o+=",\"locked\":";boolean(x.locked);
  o+=",\"favorite\":";boolean(x.favorite);
  o+=",\"note\":";str(x.note);o+=",\"textContent\":";str(x.text_content);
  o+=",\"tags\":[";
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';str(x.tags[k]);}
  o+="],\"valid\":";boolean(st.valid);
  o+=",\"state\":";str(st.state);o+=",\"active\":";str(st.active);
  o+=",\"code\":";str(st.code);
  o+=",\"pixels\":";num(st.pixels);
  o+=",\"degraded\":";boolean(st.degraded);
  o+=",\"awaitingFrames\":";boolean(st.awaiting_frames);
  o+=",\"textBlocked\":";boolean(st.text_blocked);
  o+=",\"modeOk\":";boolean(st.mode_ok);
  o+=",\"safetyOk\":";boolean(st.safety_ok);
  o+=",\"litPixels\":";num(st.lit_pixels);
  o+=",\"budgetPct\":";num(st.budget_pct);
  o+=",\"loadPct\":";num(st.load_pct);
  o+=",\"estRenderUs\":";num(st.est_render_us);
  o+=",\"textBytes\":";num(st.text_bytes);
  o+=",\"colorCount\":";num(st.color_count);
  o+=",\"framesRendered\":";num(st.frames_rendered);
  o+=",\"uniqueColors\":";num(st.unique_colors);
  o+=",\"litFixtures\":";num(st.lit_fixtures);
  o+=",\"gridFixtures\":";num(st.grid_fixtures);
  o+=",\"clippedPixels\":";num(st.clipped_pixels);
  o+=",\"paletteState\":";str(st.palette_state);
  o+=",\"rasterHash\":";str(st.raster_hash);
  o+=",\"meanDimmerX1000\":";num(st.mean_dimmer_x1000);
  o+=",\"coverageX1000\":";num(st.coverage_x1000);
  o+=",\"ditherApplied\":";boolean(st.dither_applied);
  o+=",\"renderState\":";str(st.render_state);
  o+=",\"incomplete\":";boolean(st.incomplete);
  o+=",\"meanLumX1000\":";num(st.mean_lum_x1000);
  o+=",\"contrastX100\":";num(st.contrast_x100);
  o+=",\"coveragePct\":";num(st.coverage_pct);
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
} // namespace lumen::bmpdepth

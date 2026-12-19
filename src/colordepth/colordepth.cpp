#include "lumen/colordepth/colordepth.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
namespace lumen::colordepth {
namespace {
std::string lower(std::string s){for(char&c:s)c=char(std::tolower((unsigned char)c));return s;}
bool has(std::string_view h,std::string_view n){
 if(n.empty())return true;if(n.size()>h.size())return false;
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
 if(p==std::string_view::npos)break;a=p+1;}return o;}
std::string jesc(std::string_view s){std::string o;for(char c:s){if(c=='"'||c=='\\'){o+='\\';o+=c;}
 else if(c=='\n')o+="\\n";else o+=c;}return o;}
std::string tags_str(const Mix&x){std::string o;for(size_t i=0;i<x.tags.size();i++){if(i)o+=",";o+=x.tags[i];}return o;}
bool fail(std::string*e,const char*m){if(e)*e=m;return false;}
const char* kModels[]={"CMY","RGB","RGBW","RGBWA","RGBWAUV","CTC"};
bool model_ok(std::string_view m){for(auto*k:kModels)if(m==k)return true;return false;}
int channels_of(std::string_view m){
 if(m=="CMY"||m=="RGB")return 3;if(m=="RGBW")return 4;if(m=="RGBWA")return 5;
 if(m=="RGBWAUV")return 6;if(m=="CTC")return 1;return 0;}
int clamp255(double v){return int(std::clamp(std::lround(v),0L,255L));}
// Tanner Helland kelvin->RGB approximation (declared, preview only).
void kelvin_rgb(int kelvin,int&r,int&g,int&b){
 double t=std::clamp(kelvin,1000,40000)/100.0;
 r=t<=66?255:clamp255(329.698727446*std::pow(t-60,-0.1332047592));
 g=t<=66?clamp255(99.4708025861*std::log(t)-161.1195681661)
        :clamp255(288.1221695283*std::pow(t-60,-0.0755148492));
 b=t>=66?255:(t<=19?0:clamp255(138.5177312231*std::log(t-10)-305.0447927307));}
// Rough inverse: blue/red ratio -> kelvin (approx, for CTC conversion).
int rgb_kelvin(int r,int g,int b){
 if(r<=0&&g<=0&&b<=0)return 3200;
 double ratio=double(std::max(b,1))/double(std::max(r,1));
 double k=1800+ (std::log10(ratio)+1.0)/2.0*10200;  // 0.1->1800, 10->12000
 return int(std::clamp(std::lround(k),1800L,12000L));}
std::string mix_line(const Mix&x){std::ostringstream o;
 o<<"mix "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.model)<<' '<<x.r<<' '<<x.g<<' '<<x.b
  <<' '<<x.w<<' '<<x.a<<' '<<x.uv<<' '<<x.c<<' '<<x.m<<' '<<x.y<<' '<<x.kelvin
  <<' '<<x.intensity<<' '<<x.fade_ms<<' '<<(x.locked?1:0)<<' '<<(x.favorite?1:0)
  <<' '<<esc(tags_str(x))<<' '<<esc(x.note);return o.str();}
bool parse_mix(const std::vector<std::string>&t,Mix&x,bool v1){
 if(t.size()<(v1?14u:20u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.model=unesc(t[i++]);
 x.r=std::stoi(t[i++]);x.g=std::stoi(t[i++]);x.b=std::stoi(t[i++]);
 x.w=std::stoi(t[i++]);x.a=std::stoi(t[i++]);x.uv=std::stoi(t[i++]);
 x.c=std::stoi(t[i++]);x.m=std::stoi(t[i++]);x.y=std::stoi(t[i++]);
 x.kelvin=std::stoi(t[i++]);
 if(!v1){x.intensity=std::stoi(t[i++]);x.fade_ms=std::stoi(t[i++]);
  x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
  auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
  x.note=unesc(t[i++]);}
 return true;}catch(...){return false;}}
std::string signature(const Mix&x){return x.id+"|"+x.model+"|"+std::to_string(x.r)
 +"|"+std::to_string(x.g)+"|"+std::to_string(x.b)+"|"+std::to_string(x.kelvin)
 +"|"+std::to_string(x.intensity);}
} // namespace
int kelvin_to_mired(int kelvin){return kelvin>0?int(std::lround(1000000.0/kelvin)):0;}
int mired_to_kelvin(double mired){return mired>0?int(std::lround(1000000.0/mired)):0;}
Stats stats(const Mix&x){Stats s;s.channels=channels_of(x.model);
 double f=x.intensity/100.0;double R=0,G=0,B=0;
 if(x.model=="CMY"){R=255-x.c;G=255-x.m;B=255-x.y;s.drive_sum=x.c+x.m+x.y;}
 else if(x.model=="CTC"){int r,g,b;kelvin_rgb(x.kelvin>0?x.kelvin:3200,r,g,b);
  R=r;G=g;B=b;s.drive_sum=x.intensity*255/100;}
 else{R=x.r+x.w+x.a;G=x.g+x.w+0.55*x.a;B=x.b+x.w+0.25*x.uv;
  s.drive_sum=x.r+x.g+x.b;
  if(x.model!="RGB")s.drive_sum+=x.w;
  if(x.model=="RGBWA"||x.model=="RGBWAUV")s.drive_sum+=x.a;
  if(x.model=="RGBWAUV")s.drive_sum+=x.uv;}
 s.clipped=(R>255||G>255||B>255);
 s.out_r=clamp255(R*f);s.out_g=clamp255(G*f);s.out_b=clamp255(B*f);
 s.black=(s.out_r==0&&s.out_g==0&&s.out_b==0&&x.uv==0);
 s.uv_only=(x.uv>0&&s.out_r<8&&s.out_g<8&&s.out_b<8);
 s.luminance=(0.2126*s.out_r+0.7152*s.out_g+0.0722*s.out_b)/255.0;
 int mx=std::max({s.out_r,s.out_g,s.out_b}),mn=std::min({s.out_r,s.out_g,s.out_b});
 s.saturation=mx>0?double(mx-mn)/mx:0;
 s.mired=x.kelvin>0?1000000.0/x.kelvin:0;
 s.power_proxy=s.drive_sum/255.0*f;
 char buf[8];std::snprintf(buf,sizeof buf,"#%02X%02X%02X",s.out_r,s.out_g,s.out_b);
 s.hex=buf;return s;}
bool validate(const Mix&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!model_ok(x.model))return fail(e,"modello sconosciuto (CMY/RGB/RGBW/RGBWA/RGBWAUV/CTC)");
 for(int v:{x.r,x.g,x.b,x.w,x.a,x.uv,x.c,x.m,x.y})
  if(v<0||v>255)return fail(e,"drive fuori range 0..255");
 if(x.model=="CTC"&&(x.kelvin<1800||x.kelvin>12000))
  return fail(e,"CTC kelvin fuori range 1800..12000");
 if(x.kelvin!=0&&(x.kelvin<1800||x.kelvin>12000))
  return fail(e,"kelvin fuori range 1800..12000 (0=unset)");
 if(x.intensity<0||x.intensity>100)return fail(e,"intensita fuori range 0..100");
 if(x.fade_ms<0||x.fade_ms>600000)return fail(e,"fade fuori range 0..600000ms");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
bool convert_model(Mix&x,std::string_view target,std::string*e){
 if(!model_ok(target))return fail(e,"modello target sconosciuto");
 if(!validate(x,e))return false;
 auto s=stats(x);  // preview RGB at current intensity; renormalize drives
 double f=x.intensity>0?100.0/x.intensity:1.0;
 int R=clamp255(s.out_r*f),G=clamp255(s.out_g*f),B=clamp255(s.out_b*f);
 Mix o=x;o.model=std::string(target);
 o.r=o.g=o.b=o.w=o.a=o.uv=o.c=o.m=o.y=0;
 if(target=="CMY"){o.c=255-R;o.m=255-G;o.y=255-B;o.kelvin=0;}
 else if(target=="CTC"){o.kelvin=x.kelvin>0?x.kelvin:rgb_kelvin(R,G,B);}
 else{
  int w=0,a=0;
  if(target!="RGB"){w=std::min({R,G,B});R-=w;G-=w;B-=w;}
  if(target=="RGBWA"||target=="RGBWAUV"){a=std::min(R,int(G/0.55));a=std::min(a,255);
   // only take amber share that does not overshoot green
   if(a>0&&G-int(0.55*a)<0)a=0;R-=a;G-=int(0.55*a);}
  o.r=clamp255(R);o.g=clamp255(G);o.b=clamp255(B);o.w=w;o.a=a;
  o.uv=(target=="RGBWAUV")?x.uv:0;  // UV has no RGB preview: carried over
  o.kelvin=0;}
 if(!validate(o,e))return false;
 x=o;return true;}
Registry::Registry(){
 Mix a;a.id="mix-magenta";a.name="Magenta RGBWAUV";a.model="RGBWAUV";
 a.r=255;a.g=0;a.b=180;a.w=20;a.a=0;a.uv=60;a.fade_ms=2000;a.favorite=true;
 a.tags={"concert","magenta"};a.note="seed etichettato demo";
 Mix b;b.id="mix-ctc3200";b.name="CTC 3200K";b.model="CTC";b.kelvin=3200;
 b.fade_ms=3000;b.tags={"theatre","ctc"};
 Mix c;c.id="mix-cmy-teal";c.name="CMY Teal";c.model="CMY";
 c.c=200;c.m=40;c.y=120;c.tags={"concert","cmy"};
 mixes_={a,b,c};
 Mix t=a;t.id="tpl-concert";t.name="Concert saturated";templates_.push_back(t);
 t=b;t.id="tpl-theatre";t.name="Theatre CTC 3200";templates_.push_back(t);
 t=c;t.id="tpl-cmy";t.name="CMY wash";templates_.push_back(t);
 log("seed demo (TX OFF)");}
const Mix* Registry::find(std::string_view id)const{
 for(auto&x:mixes_)if(x.id==id)return &x;return nullptr;}
Mix* Registry::find_mut(std::string_view id){
 for(auto&x:mixes_)if(x.id==id)return &x;return nullptr;}
bool Registry::upsert(Mix x,std::string*e){if(!validate(x,e))return false;
 if(auto*q=find_mut(x.id)){if(q->locked&&!(x==*q))return fail(e,"mix bloccato (locked)");
  *q=std::move(x);}else mixes_.push_back(std::move(x));
 log("upsert");return true;}
bool Registry::remove(std::string_view id,std::string*e){auto*q=find_mut(id);
 if(!q)return fail(e,"mix non trovato");
 if(q->locked)return fail(e,"mix bloccato (locked)");
 mixes_.erase(std::remove_if(mixes_.begin(),mixes_.end(),
  [&](const Mix&x){return x.id==id;}),mixes_.end());log("remove");return true;}
bool Registry::duplicate(std::string_view id,std::string nid,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"mix non trovato");
 if(find(nid))return fail(e,"id duplicato");
 Mix x=*q;x.id=nid;x.name+=" copy";x.locked=false;
 return upsert(std::move(x),e);}
bool Registry::rename(std::string_view id,std::string name,std::string*e){
 auto*q=find_mut(id);if(!q)return fail(e,"mix non trovato");
 if(q->locked)return fail(e,"mix bloccato (locked)");
 if(name.empty())return fail(e,"nome vuoto");
 q->name=std::move(name);log("rename");return true;}
bool Registry::move(std::string_view id,int delta,std::string*e){
 int i=-1;for(int k=0;k<(int)mixes_.size();k++)if(mixes_[k].id==id)i=k;
 if(i<0)return fail(e,"mix non trovato");
 int j=std::clamp(i+delta,0,(int)mixes_.size()-1);
 Mix x=mixes_[i];mixes_.erase(mixes_.begin()+i);
 mixes_.insert(mixes_.begin()+j,x);log("move");return true;}
bool Registry::set_locked(std::string_view id,bool v,std::string*e){
 auto*q=find_mut(id);if(!q)return fail(e,"mix non trovato");q->locked=v;log("lock");return true;}
bool Registry::set_favorite(std::string_view id,bool v,std::string*e){
 auto*q=find_mut(id);if(!q)return fail(e,"mix non trovato");q->favorite=v;log("favorite");return true;}
bool Registry::set_note(std::string_view id,std::string note,std::string*e){
 auto*q=find_mut(id);if(!q)return fail(e,"mix non trovato");
 if(q->locked)return fail(e,"mix bloccato (locked)");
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
  else if(op=="intensity"){int v=std::clamp(q->intensity+num,0,100);
      ok=v!=q->intensity;q->intensity=v;}
  else if(op=="kelvin"){if(q->kelvin<=0)ok=false;
      else{int v=std::clamp(q->kelvin+num,1800,12000);
      ok=v!=q->kelvin;q->kelvin=v;}}
  else if(op=="fade"){int v=std::clamp(q->fade_ms+num,0,600000);
      ok=v!=q->fade_ms;q->fade_ms=v;}
  else if(op=="convert"){Mix x=*q;ok=convert_model(x,arg);if(ok)*q=x;}
  else ok=false;
  if(ok)r.changed++;}
 log("batch "+std::string(op));return r;}
std::vector<Mix> Registry::search(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{std::vector<Mix>o;
 std::string needle=lower(std::string(text));
 for(auto&x:mixes_){if(fav&&!x.favorite)continue;
  if(locked&&!x.locked)continue;
  if(!tag.empty()&&std::find(x.tags.begin(),x.tags.end(),tag)==x.tags.end())continue;
  if(!needle.empty()){
   std::string hay=lower(x.id+" "+x.name+" "+x.model+" "+tags_str(x)+" "
                         +x.note+" "+std::to_string(x.kelvin));
   if(hay.find(needle)==std::string::npos)continue;}
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=st.luminance;break;case 2:k=st.saturation;break;
    case 3:k=o[i].kelvin;break;case 4:k=o[i].fade_ms;break;
    case 5:k=st.power_proxy;break;default:k=0;}
   keys.emplace_back(k,i);}
  std::sort(keys.begin(),keys.end(),[&](auto&a,auto&b){
   return desc?a.first>b.first:a.first<b.first;});
  std::vector<Mix> sorted;sorted.reserve(o.size());
  for(auto&k:keys)sorted.push_back(o[k.second]);
  o=std::move(sorted);}
 else if(desc)std::reverse(o.begin(),o.end());
 return o;}
std::vector<std::string> Registry::diagnostics()const{std::vector<std::string>o;
 std::set<std::string> names;
 for(auto&x:mixes_){auto s=stats(x);
  if(s.black)o.push_back(x.id+": mix nero (preview 0,0,0)");
  if(s.clipped)o.push_back(x.id+": clipping preview (drive sommati >255)");
  if(s.uv_only)o.push_back(x.id+": solo UV (preview quasi nero)");
  if(x.model=="CTC"&&x.kelvin<2200)o.push_back(x.id+": CTC molto calda (<2200K)");
  if(x.model=="CTC"&&x.kelvin>8000)o.push_back(x.id+": CTC molto fredda (>8000K)");
  if(x.intensity==0)o.push_back(x.id+": intensita 0%");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");
  if(x.fade_ms>10000)o.push_back(x.id+": fade molto lungo (>10s)");}
 if(mixes_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,model,r,g,b,w,a,uv,c,m,y,kelvin,mired,intensity,fade_ms,hex,luminance,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | model | kelvin | intensity | hex |\n|---|---|---|---|---|---|\n";
 else o<<"COLOR MIXING REPORT (registry, intent only, approx preview, TX OFF)\n";
 for(auto&x:mixes_){auto s=stats(x);char buf[768];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%.0f,%d,%d,%s,%.3f,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.model.c_str(),x.r,x.g,x.b,x.w,x.a,x.uv,x.c,x.m,x.y,
   x.kelvin,s.mired,x.intensity,x.fade_ms,s.hex.c_str(),s.luminance,
   x.locked?1:0,x.favorite?1:0,tags_str(x).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %d | %d | %s |\n",
   x.id.c_str(),x.name.c_str(),x.model.c_str(),x.kelvin,x.intensity,s.hex.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s model=%s drives=%d,%d,%d,%d,%d,%d cmy=%d,%d,%d kelvin=%d mired=%.0f int=%d%% fade=%dms preview=%s lum=%.2f%s%s\n",
   x.id.c_str(),x.name.c_str(),x.model.c_str(),x.r,x.g,x.b,x.w,x.a,x.uv,x.c,x.m,x.y,
   x.kelvin,s.mired,x.intensity,x.fade_ms,s.hex.c_str(),s.luminance,
   x.locked?" locked":"",s.black?" BLACK":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-COLOR-2\n";
 o<<"safety txOff=1 intentOnly=1 approxPreview=1\n";
 for(auto&x:mixes_)o<<mix_line(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<mix_line(t).substr(4)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-COLOR-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-COLOR-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-COLOR-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-COLOR-2"))
  return fail(e,"header codec non riconosciuto");
 i++;Registry tmp;tmp.mixes_.clear();tmp.templates_.clear();tmp.saved_.clear();
 for(;i<lines.size();i++){auto&t=lines[i];
  if(t.empty()||t=="end")continue;
  auto tok=split(t,' ');
  if(tok[0]=="safety")continue;
  if(tok[0]=="mix"||tok[0]=="template"){Mix x;
   if(!parse_mix(tok,x,v1)||!validate(x,e))return fail(e,"riga mix non valida");
   (tok[0]=="mix"?tmp.mixes_:tmp.templates_).push_back(x);}
  else if(tok[0]=="saved"&&tok.size()>=3)tmp.saved_.emplace_back(unesc(tok[1]),unesc(tok[2]));
  else if(tok[0]=="teach-excluded"&&tok.size()>=2)tmp.teach_excluded_.push_back(unesc(tok[1]));
  else return fail(e,"riga codec sconosciuta");}
 std::set<std::string> ids;for(auto&x:tmp.mixes_)if(!ids.insert(x.id).second)
  return fail(e,"id duplicati nel codec");
 mixes_=tmp.mixes_;templates_=tmp.templates_;saved_=tmp.saved_;
 teach_excluded_=tmp.teach_excluded_;staged_.clear();log("decode");return true;}
bool Registry::import_policy(std::string_view data,int policy,std::string*e,BatchResult*counts){
 Registry tmp;if(!tmp.decode(data,e))return false;BatchResult r;
 if(policy==0){for(auto&x:tmp.mixes_)if(find(x.id))return fail(e,"conflitto id (policy reject)");}
 for(auto x:tmp.mixes_){auto*q=find_mut(x.id);
  if(!q){mixes_.push_back(x);r.changed++;continue;}
  if(policy==1){r.missing++;continue;}
  if(policy==2){if(q->locked){r.skipped_locked++;continue;}*q=x;r.changed++;continue;}
  if(policy==3){std::string base=x.id+"-imported";x.id=base;int k=2;
   while(find(x.id))x.id=base+std::to_string(k++);
   x.locked=false;mixes_.push_back(x);r.changed++;continue;}
  r.missing++;}
 if(counts)*counts=r;log("import");return true;}
bool Registry::add_template_from(std::string_view pid,std::string tid,std::string name,std::string*e){
 auto*q=find(pid);if(!q)return fail(e,"mix non trovato");
 for(auto&t:templates_)if(t.id==tid)return fail(e,"template duplicato");
 Mix t=*q;t.id=tid;t.name=name;t.locked=false;templates_.push_back(t);
 log("template-add");return true;}
bool Registry::rename_template(std::string_view tid,std::string name,std::string*e){
 for(auto&t:templates_)if(t.id==tid){if(name.empty())return fail(e,"nome vuoto");
  t.name=std::move(name);return true;}return fail(e,"template non trovato");}
bool Registry::remove_template(std::string_view tid,std::string*e){
 auto n=templates_.size();templates_.erase(std::remove_if(templates_.begin(),templates_.end(),
  [&](const Mix&t){return t.id==tid;}),templates_.end());
 return templates_.size()!=n?true:fail(e,"template non trovato");}
bool Registry::instantiate_template(std::string_view tid,std::string id,std::string name,std::string*e){
 for(auto&t:templates_)if(t.id==tid){Mix x=t;x.id=id;x.name=name;x.locked=false;
  if(find(id))return fail(e,"id duplicato");
  return upsert(std::move(x),e);}
 return fail(e,"template non trovato");}
bool Registry::save_search(std::string name,std::string query,std::string*e){
 if(name.empty())return fail(e,"nome ricerca vuoto");
 for(auto&s:saved_)if(s.first==name){s.second=query;return true;}
 saved_.emplace_back(std::move(name),std::move(query));return true;}
std::optional<std::string> Registry::saved_search(std::string_view name)const{
 for(auto&s:saved_)if(s.first==name)return s.second;return std::nullopt;}
bool Registry::delete_saved_search(std::string_view name){auto n=saved_.size();
 saved_.erase(std::remove_if(saved_.begin(),saved_.end(),
  [&](auto&s){return s.first==name;}),saved_.end());return saved_.size()!=n;}
std::vector<std::string> Registry::saved_search_names()const{
 std::vector<std::string>o;for(auto&s:saved_)o.push_back(s.first);return o;}
std::string Registry::ai_read()const{std::ostringstream o;
 o<<"mixes="<<mixes_.size()<<" templates="<<templates_.size()<<" txOff=1";
 for(auto&x:mixes_){auto s=stats(x);
  o<<"\n"<<x.id<<" model "<<x.model<<" preview "<<s.hex
   <<" kelvin "<<x.kelvin<<(s.black?" black":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*model;int r,g,b,w,a,uv,c,m,y,kelvin,fade;};
 static const Base bases[]={
  {"concert","RGBWAUV",255,0,180,20,0,60,0,0,0,0,2000},
  {"theatre","CTC",0,0,0,0,0,0,0,0,0,3200,5000},
  {"club","RGBWAUV",0,80,255,0,0,200,0,0,0,0,0},
  {"broadcast","CTC",0,0,0,0,0,0,0,0,0,5600,1500},
  {"corporate","RGBW",200,210,255,180,0,0,0,0,0,0,2500},
  {"worship","RGBWA",255,170,80,60,200,0,0,0,0,0,4000},
  {"custom","CMY",0,0,0,0,0,0,120,60,40,0,2000}};
 const Base* bs=&bases[6];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Mix x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" mix";x.model=bs->model;
  x.r=clamp255(bs->r+variant*4);x.g=clamp255(bs->g+variant*6);
  x.b=clamp255(bs->b-variant*4);x.w=bs->w;x.a=bs->a;x.uv=bs->uv;
  x.c=clamp255(bs->c+variant*5);x.m=bs->m;x.y=bs->y;
  x.kelvin=bs->kelvin?std::clamp(bs->kelvin+variant*100,1800,12000):0;
  x.intensity=std::clamp(40+energy/2,0,100);
  x.fade_ms=std::clamp(bs->fade+(50-energy)*20,0,600000);
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.note="proposta AI deterministica, preview approssimata da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:mixes_){if(fav_only&&!q.favorite)continue;
   for(auto&t:x.tags)if(std::find(q.tags.begin(),q.tags.end(),t)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  if(stats(x).black)score-=25;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "modello scopo + tag preferiti + fit intensita/fade"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.mix);
 std::ostringstream o;o<<(validate(p.mix,&e)?"valid":"invalid: "+e)
  <<(find(p.mix.id)?" duplicate-id":"")<<(s.black?" black":"")
  <<" model "<<p.mix.model<<" preview "<<s.hex<<" kelvin "<<p.mix.kelvin
  <<" mired "<<int(s.mired)<<" score "<<p.score<<" txOff=1";return o.str();}
bool Registry::apply_proposal(const Proposal&p,std::string*e){
 if(find(p.mix.id))return fail(e,"id duplicato");
 if(!validate(p.mix,e))return false;
 mixes_.push_back(p.mix);log("ai-apply");return true;}
bool Registry::teach(std::string_view verdict,const Proposal&p,std::string*e){
 if(verdict=="accept"){log("teach-accept");return true;}
 if(verdict=="reject"){teach_excluded_.push_back(signature(p.mix));
  log("teach-reject");return true;}
 if(verdict=="edit"){log("teach-edit");return true;}
 return fail(e,"verdict teach sconosciuto");}
std::string Registry::explain(const Proposal&p)const{std::ostringstream o;
 o<<"purpose="<<p.purpose<<" score="<<p.score<<" rationale="<<p.rationale
  <<" inputs=registry "<<mixes_.size()<<" mixes, teach-excluded "<<teach_excluded_.size()
  <<" envelope=drive 0..255, kelvin 1800..12000, preview approssimata, intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"mix non trovato");
 if(!validate(*q,e))return false;
 if(stats(*q).black)return fail(e,"mix nero: intent rifiutato");
 staged_=std::string(id);log("stage-intent");return true;}
bool Registry::request_output(bool on,std::string*e)const{
 if(on)return fail(e,"output bloccato: demo mode, TX OFF (interlock)");
 return true;}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{std::ostringstream o;
 auto rows=search(text,sort_idx,desc,tag,fav,locked);
 o<<"{\"txOff\":true,\"count\":"<<mixes_.size()<<",\"shown\":"<<rows.size()
  <<",\"staged\":\""<<jesc(staged_)<<"\",\"mixes\":[";
 for(size_t i=0;i<rows.size();i++){auto&x=rows[i];auto s=stats(x);if(i)o<<',';
  o<<"{\"id\":\""<<jesc(x.id)<<"\",\"name\":\""<<jesc(x.name)<<"\",\"model\":\""
   <<jesc(x.model)<<"\",\"r\":"<<x.r<<",\"g\":"<<x.g<<",\"b\":"<<x.b
   <<",\"w\":"<<x.w<<",\"a\":"<<x.a<<",\"uv\":"<<x.uv
   <<",\"c\":"<<x.c<<",\"m\":"<<x.m<<",\"y\":"<<x.y
   <<",\"kelvin\":"<<x.kelvin<<",\"intensity\":"<<x.intensity
   <<",\"fadeMs\":"<<x.fade_ms<<",\"locked\":"<<(x.locked?"true":"false")
   <<",\"favorite\":"<<(x.favorite?"true":"false")<<",\"note\":\""<<jesc(x.note)
   <<"\",\"tags\":[";
  for(size_t k=0;k<x.tags.size();k++){if(k)o<<',';o<<'"'<<jesc(x.tags[k])<<'"';}
  o<<"],\"hex\":\""<<s.hex<<"\",\"luminance\":"<<s.luminance
   <<",\"saturation\":"<<s.saturation<<",\"mired\":"<<s.mired
   <<",\"channels\":"<<s.channels<<",\"powerProxy\":"<<s.power_proxy
   <<",\"black\":"<<(s.black?"true":"false")
   <<",\"clipped\":"<<(s.clipped?"true":"false")<<"}";}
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
} // namespace lumen::colordepth

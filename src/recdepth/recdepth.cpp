#include "lumen/recdepth/recdepth.hpp"
#include "lumen/stagecapture/stagecapture.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::recdepth {
namespace {
namespace sc = lumen::stagecapture;
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"rec":o;}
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
 mix(x.mode);mix(x.layout);mix(x.reference);mix(x.description);
 int v[]={x.probe_points,x.resolved_target_pct,x.residual_tolerance_pct,x.cameras,
  x.confidence_floor_pct,x.baseline_x10,x.noise_px_x10,x.probe_budget_ms,
  x.ops_budget,x.error_cap_mm,x.outlier_cap_x10,x.references,
  x.confidence_pct,x.unresolved_cap_pct,x.distance_x10,x.sample_pct,
  x.min_headroom_pct,x.untested_cap,x.scale_required,x.confirm_required,
  x.allow_export,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.mode,{"theatre","concert","club","arena","studio","outdoor","broadcast","custom"}))return bad("mode non valido");
 if(!in_list(x.layout,{"arc","line","grid","orbit"}))return bad("layout non valido (arc|line|grid|orbit)");
 if(!in_list(x.reference,{"segment","height","single","multi"}))return bad("reference non valido (segment|height|single|multi)");
 if(x.probe_points<6||x.probe_points>64)return bad("probe-points 6..64");
 if(x.resolved_target_pct<10||x.resolved_target_pct>100)return bad("resolved-target 10..100");
 if(x.residual_tolerance_pct<0||x.residual_tolerance_pct>100)return bad("residual tolerance 0..100");
 if(x.cameras<1||x.cameras>9)return bad("cameras 1..9");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.baseline_x10<0||x.baseline_x10>180)return bad("baseline 0..180 (x10 m)");
 if(x.noise_px_x10<0||x.noise_px_x10>40)return bad("noise 0..40 (x10 px)");
 if(x.probe_budget_ms<10||x.probe_budget_ms>2000)return bad("probe budget 10..2000ms");
 if(x.ops_budget<0||x.ops_budget>8192)return bad("ops budget 0..8192");
 if(x.error_cap_mm<10||x.error_cap_mm>1000)return bad("error-cap 10..1000 mm");
 if(x.outlier_cap_x10<0||x.outlier_cap_x10>30)return bad("outlier-cap 0..30 %");
 if(x.references<0||x.references>60)return bad("references 0..60");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.unresolved_cap_pct<0||x.unresolved_cap_pct>100)return bad("unresolved cap pct 0..100");
 if(x.distance_x10<0||x.distance_x10>300)return bad("distance 0..300 (x10 m)");
 if(x.sample_pct<0||x.sample_pct>100)return bad("sample 0..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.untested_cap<0||x.untested_cap>64)return bad("untested cap 0..64");
 if((x.scale_required!=0&&x.scale_required!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_export!=0&&x.allow_export!=1))return bad("flag reconstruction 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, virtual only)");
 return true;
}
RecMetrics rec_metrics_uncached(const Profile& x){
 RecMetrics m;
 // Real lumen::stagecapture probe: deterministic SYNTHETIC
 // annotated points with known truth -> projectToShot (+noise/
 // outlier annotation error) -> rayForAnnotation -> triangulate
 // (least squares, residuals/confidence) -> estimateScale
 // (median+MAD) -> full CaptureSession reconstruct() subset.
 // RMS error is measured against truth. No camera/image/CV,
 // never rigging data, profile never applied to Stage Designer.
 int want=clampi(x.probe_points,6,64);
 int sampled=clampi((int)std::lround(want*clampi(x.sample_pct,0,100)/100.0),0,want);
 if(x.sample_pct>0&&sampled==0)sampled=1;
 int ncams=clampi(x.cameras,1,9);
 double baseline=std::max(0,x.baseline_x10)/10.0;
 double dist=std::max(10,x.distance_x10)/10.0;
 double noise_px=std::max(0,x.noise_px_x10)/10.0;
 int errors=0, checks=0;
 // camera rig by layout (metres, stage at origin, audience +z)
 std::vector<sc::Shot> shots;
 for(int c=0;c<ncams;c++){
  double f=ncams>1?(double)c/(ncams-1)-0.5:0.0;
  sc::Vec3 pos{0,3.0,dist};
  if(x.layout=="line")pos={f*baseline,3.0,dist};
  else if(x.layout=="grid")pos={f*baseline,(c%2?5.0:2.0),dist+(c%2?2.0:0.0)};
  else if(x.layout=="orbit"){double a=f*1.6;pos={std::sin(a)*dist,3.5,std::cos(a)*dist};}
  else{double a=baseline>0?f*baseline/std::max(dist,1.0):0;  // arc
       pos={std::sin(a)*dist,3.0+f*1.5,std::cos(a)*dist};}
  sc::Shot sh;sh.id=(std::uint64_t)(c+1);sh.name="cam"+std::to_string(c+1);
  sh.widthPx=1920;sh.heightPx=1080;
  sh.pose.position=pos;sh.pose.target={0,2.5,-1};sh.pose.fovVerticalDeg=50;
  sh.pose.known=true;shots.push_back(sh);}
 // deterministic synthetic truth points in the stage box
 auto truth=[&](int i){double a=std::fmod(i*0.6180339887,1.0);
  double b=std::fmod(i*0.7548776662,1.0),d=std::fmod(i*0.5698402909,1.0);
  return sc::Vec3{-6+12*a,0.5+5.5*b,-4+6*d};};
 auto annotate=[&](const sc::Shot& sh,sc::Vec3 p,int i,int c,sc::Vec2& uv){
  auto pr=sc::projectToShot(sh,p);if(!pr)return false;
  double n1=std::sin(i*12.9898+c*78.233)*43758.5453;
  double n2=std::sin(i*26.651+c*11.135)*28001.8384;
  double fx=(n1-std::floor(n1)-0.5)*2, fy=(n2-std::floor(n2)-0.5)*2;
  uv={pr->x+fx*noise_px/1920.0,pr->y+fy*noise_px/1080.0};
  int slot=(i*7+c*13)%100;  // deterministic outlier share
  if(slot<x.outlier_cap_x10){uv.x+=0.02;uv.y-=0.015;}
  return uv.x>=0&&uv.x<=1&&uv.y>=0&&uv.y<=1;};
 int resolved=0,unresolved=0,high_res=0,false_res=0,annotations=0;
 double err_ss=0,res_ss=0,conf_sum=0;
 std::vector<sc::Vec3> est_pts;std::vector<int> est_idx;
 for(int i=0;i<sampled;i++){
  sc::Vec3 tp=truth(i);std::vector<sc::Ray> rays;
  for(int c=0;c<ncams;c++){sc::Vec2 uv;
   if(!annotate(shots[c],tp,i,c,uv))continue;
   auto ray=sc::rayForAnnotation(shots[c],uv);
   if(ray){rays.push_back(*ray);annotations++;}}
  auto t=sc::triangulate(rays);
  if(!t.ok){unresolved++;continue;}
  resolved++;est_pts.push_back(t.point);est_idx.push_back(i);
  double dx=t.point.x-tp.x,dy=t.point.y-tp.y,dz=t.point.z-tp.z;
  double err=std::sqrt(dx*dx+dy*dy+dz*dz);
  err_ss+=err*err;res_ss+=t.residualRmsM*t.residualRmsM;
  conf_sum+=t.confidence;
  if(t.residualRmsM*1000.0>x.error_cap_mm)high_res++;
  if(err*1000.0>x.error_cap_mm)false_res++;}
 double rms_mm=resolved?std::sqrt(err_ss/resolved)*1000.0:0;
 double mean_res_mm=resolved?std::sqrt(res_ss/resolved)*1000.0:0;
 // metric scale: known segment lengths between truth points vs
 // measured between estimates; robust estimateScale (MAD).
 double scale_err_pct=0;bool scale_ok=false;
 if(x.references>0&&(int)est_pts.size()>=2){
  std::vector<sc::ScaleObservation> obs;
  int nref=std::min(x.references,(int)est_pts.size()-1);
  for(int k=0;k<nref;k++){
   sc::Vec3 a=truth(est_idx[k]),b=truth(est_idx[k+1]);
   double known=std::sqrt((a.x-b.x)*(a.x-b.x)+(a.y-b.y)*(a.y-b.y)+(a.z-b.z)*(a.z-b.z));
   sc::Vec3 e=est_pts[k],f=est_pts[k+1];
   double meas=std::sqrt((e.x-f.x)*(e.x-f.x)+(e.y-f.y)*(e.y-f.y)+(e.z-f.z)*(e.z-f.z));
   if(known>0.1&&meas>0.01)obs.push_back({(std::uint64_t)(k+1),"segment",meas,known,0,0,false});}
  if(x.outlier_cap_x10>0&&obs.size()>=3)
   obs.push_back({99,"outlier",obs[0].measuredUnits*1.5,obs[0].knownLengthM,0,0,false});
  auto est=sc::estimateScale(obs);
  if(est.ok){scale_ok=true;scale_err_pct=std::abs(est.metresPerUnit-1.0)*100.0;checks++;}
  else if(!obs.empty())errors++;}
 // full session pipeline on a subset (opt-in gate honoured)
 int sess_res=0,sess_tot=0;
 {sc::CaptureSession off;  // disabled by default: must refuse
  if(!sc::reconstruct(off).ok)checks++;else errors++;
  sc::CaptureSession sess;sess.config.enabled=true;
  for(auto&sh:shots)sess.addShot(sh);
  int nent=std::min(sampled,12);sess_tot=nent;
  for(int i=0;i<nent;i++){sc::CaptureEntity e;e.id=(std::uint64_t)(i+1);
   e.name="pt"+std::to_string(i+1);e.kind=sc::EntityKind::Generic;
   sess.addEntity(e);
   for(int c=0;c<ncams;c++){sc::Vec2 uv;
    if(!annotate(shots[c],truth(i),i,c,uv))continue;
    sc::Annotation an;an.shotId=shots[c].id;an.entityId=e.id;
    an.role=sc::PointRole::Center;an.uv=uv;sess.addAnnotation(an);}}
  if(nent>=2){sc::Vec3 a=truth(0),b=truth(1);
   sc::MetricReference r;r.id=1;r.label="tape";
   r.knownLengthM=std::sqrt((a.x-b.x)*(a.x-b.x)+(a.y-b.y)*(a.y-b.y)+(a.z-b.z)*(a.z-b.z));
   r.entityA=1;r.entityB=2;sess.addReference(r);}
  auto rec=sc::reconstruct(sess);
  if(rec.ok){sess_res=rec.resolvedCount();checks++;}
  else if(ncams>=2)errors++;}
 // geometry guards: parallel/single rays refused, ground plane,
 // behind-camera projection refused, scale outlier rejected.
 {sc::Ray r1{{0,2,10},{0,0,-1}},r2{{1,2,10},{0,0,-1}};
  if(!sc::triangulate({r1,r2}).ok)checks++;else errors++;
  if(!sc::triangulate({r1}).ok)checks++;else errors++;
  auto g=sc::intersectGroundPlane(sc::Ray{{0,2,10},{0,-0.2,-1}},0.0);
  if(g&&std::abs(g->y)<1e-6)checks++;else errors++;
  sc::Shot sh=shots[0];
  if(!sc::projectToShot(sh,{sh.pose.position.x,sh.pose.position.y,
      sh.pose.position.z+50}).has_value())checks++;else errors++;
  std::vector<sc::ScaleObservation> obs={{1,"a",2.0,2.0,0,0,false},
   {2,"b",3.0,3.0,0,0,false},{3,"bad",9.0,3.0,0,0,false}};
  auto est=sc::estimateScale(obs);
  if(est.ok&&std::abs(est.metresPerUnit-1.0)<0.05)checks++;else errors++;}
 m.rms_error_mm=(int)std::lround(rms_mm);
 m.mean_residual_mm=(int)std::lround(mean_res_mm);
 m.scale_error_pct_x10=(int)std::lround(scale_err_pct*10);
 m.mean_confidence_pct=resolved?(int)std::lround(100.0*conf_sum/resolved):0;
 m.session_resolved=sess_res;m.session_total=sess_tot;
 m.error_breach_mm=std::max(0,m.rms_error_mm-x.error_cap_mm);
 m.resolved_clean=resolved;m.high_residual_count=high_res;
 m.unresolved_count=unresolved;m.false_resolved=false_res;
 m.rec_checks=checks;m.annotations_checked=annotations;
 m.points_checked=sampled;m.eval_total=sampled;
 m.eval_checks=sampled+checks+annotations;
 m.points_used=want;m.points_total=want;m.sampled_points=sampled;
 m.cameras_seen=ncams;
 m.untested_pct=want>0?clampi((int)std::lround(100.0*(want-sampled)/want),0,100):100;
 m.resolved_pct=sampled>0?clampi((int)std::lround(100.0*resolved/sampled),0,100):0;
 m.ops_generated=annotations+sampled*2+checks;
 m.probe_errors=errors;
 int high_pct=sampled>0?(int)std::lround(100.0*high_res/sampled):0;
 int unres_pct=sampled>0?(int)std::lround(100.0*unresolved/sampled):0;
 bool scale_anchor=x.references>0&&scale_ok;
 bool geom_ok=ncams>=2&&baseline>=1.0;
 unsigned long long hh=profile_hash(x);
 auto mix=[&](unsigned long long v){hh^=v+1000;hh*=1099511628211ULL;};
 mix((unsigned long long)m.resolved_pct);mix((unsigned long long)m.rms_error_mm);
 mix((unsigned long long)unresolved);mix((unsigned long long)false_res);
 mix((unsigned long long)m.cameras_seen);mix((unsigned long long)checks);
 mix((unsigned long long)m.session_resolved);
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",hh);m.checksum=buf;
 m.recon_ok=errors==0&&sampled>0&&resolved>0&&(!x.scale_required||scale_anchor);
 m.eff_resolved_pct=m.resolved_pct;m.eff_resolved_target_pct=x.resolved_target_pct;
 m.eff_cameras=m.cameras_seen;m.eff_residual_tolerance_pct=x.residual_tolerance_pct;
 m.layout_name=x.layout;m.reference_kind=x.reference;
 double cost=annotations*0.01+sampled*0.005;
 m.eff_headroom_pct=x.probe_budget_ms>0?clampi((int)std::lround(
   100.0*(x.probe_budget_ms-cost)/x.probe_budget_ms),-100,100):0;
 m.within_budget=m.recon_ok&&geom_ok&&m.untested_pct<=x.untested_cap&&
  m.resolved_pct>=x.resolved_target_pct&&cost<=x.probe_budget_ms&&
  (x.ops_budget==0||m.ops_generated<=x.ops_budget)&&
  high_pct<=x.residual_tolerance_pct&&unres_pct<=x.unresolved_cap_pct&&
  m.rms_error_mm<=x.error_cap_mm;
 std::vector<std::string> codes;
 if(m.ops_generated>x.ops_budget&&x.ops_budget>0)codes.push_back("ops-over-budget");
 if(x.ops_budget==0&&m.ops_generated>0)codes.push_back("ops-budget-zero");
 if(m.untested_pct>x.untested_cap)codes.push_back("untested-over-cap");
 if(unres_pct>x.unresolved_cap_pct)codes.push_back("unresolved-over-cap");
 if(high_pct>x.residual_tolerance_pct)codes.push_back("high-residual-over-tolerance");
 if(m.resolved_pct<x.resolved_target_pct)codes.push_back("resolved-below-target");
 if(ncams<2)codes.push_back("single-camera-no-triangulation");
 if(baseline<1.0)codes.push_back("baseline-too-narrow");
 if(x.scale_required&&!scale_anchor)codes.push_back("scale-anchor-missing");
 if(m.rms_error_mm>x.error_cap_mm)codes.push_back("rms-error-over-cap");
 if(x.outlier_cap_x10>10)codes.push_back("outlier-share-high");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.recon_ok)codes.push_back("reconstruction-incomplete");
 if(m.rec_checks==0)codes.push_back("triangulation-not-observed");
 if(m.untested_pct>0)codes.push_back("untested-present");
 if(false_res>0)codes.push_back("false-resolved-present");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}

RecMetrics rec_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,RecMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 RecMetrics m=rec_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=rec_metrics(x);
 s.resolved_pct=m.resolved_pct;
 s.ops_generated=m.ops_generated;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.recon_ok=s.valid&&x.output_enabled==0&&m.error_breach_mm==0;
 int w=0;
 if(x.cameras<2)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.resolved_pct<x.resolved_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.untested_pct>x.untested_cap)w++;
 if(x.ops_budget==0)w++;
 if(x.distance_x10>200)w++;
 if(x.references==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.probe_budget_ms>100)w++;
 if(x.outlier_cap_x10>10)w++;
 if(x.error_cap_mm>500)w++;
 if(x.baseline_x10<10)w++;
 if(x.noise_px_x10>20)w++;
 s.warnings=w;
 s.score=clampi((m.resolved_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.recon_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.untested_pct<=x.untested_cap&&m.within_budget&&m.resolved_pct>=x.resolved_target_pct&&
   x.cameras>=2&&x.references>0;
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
Profile generate(std::string_view description,std::string_view mode){
 Profile p;std::string t=lower(description);int signals=0;
 p.description=std::string(description);
 p.mode=in_list(mode,{"theatre","concert","club","arena","studio","outdoor","broadcast","custom"})?std::string(mode):"custom";
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"teatro","theatre"},{"theatre","theatre"},{"theater","theatre"},
   {"concerto","concert"},{"concert","concert"},{"live","concert"},
   {"club","club"},{"discoteca","club"},
   {"arena","arena"},{"stadio","arena"},{"festival","arena"},
   {"studio","studio"},{"outdoor","outdoor"},{"esterno","outdoor"},{"aperto","outdoor"},
   {"broadcast","broadcast"},{"tv","broadcast"},{"televisione","broadcast"}})
  if(has(t,k.first)){p.mode=k.second;signals++;break;}
 // camera layout keywords; physical output is never inferred and
 // the setup only ever tightens (scale anchor required).
 if(has(t,"arco")||has(t,"arc")){p.layout="arc";signals++;}
 else if(has(t,"linea")||has(t,"line")||has(t,"frontale")){p.layout="line";signals++;}
 else if(has(t,"griglia")||has(t,"grid")){p.layout="grid";signals++;}
 else if(has(t,"orbita")||has(t,"orbit")||has(t,"giro")){p.layout="orbit";signals++;}
 if(has(t,"segmento")||has(t,"segment")||has(t,"metro")||has(t,"tape")){p.reference="segment";signals++;}
 else if(has(t,"altezza")||has(t,"height")){p.reference="height";signals++;}
 else if(has(t,"singolo")||has(t,"single")){p.reference="single";signals++;}
 else if(has(t,"multi")||has(t,"piu riferimenti")){p.reference="multi";signals++;}
 if(p.mode=="arena"||p.mode=="outdoor"){
  p.cameras=6;p.baseline_x10=140;p.distance_x10=220;p.probe_points=36;
  p.error_cap_mm=250;signals++;}
 else if(p.mode=="studio"){p.cameras=4;p.baseline_x10=60;p.distance_x10=90;
  p.error_cap_mm=100;signals++;}
 else if(p.mode=="club"){p.cameras=3;p.baseline_x10=50;p.distance_x10=100;signals++;}
 else if(p.mode=="concert"){p.cameras=5;p.baseline_x10=110;p.distance_x10=170;signals++;}
 else if(p.mode=="theatre"){p.cameras=4;p.baseline_x10=80;p.distance_x10=140;signals++;}
 if(has(t,"accendi")||has(t,"output fisico")||has(t,"physical output")||
    has(t,"dmx out")||has(t,"invia dmx")||has(t,"send dmx")||
    has(t,"trasmetti")||has(t,"transmit")||has(t,"laser")||
    has(t,"blackout")||has(t,"bypass")){
  p.allow_export=0;p.scale_required=1;
  p.note="output non inferito: TX OFF, reconstruction solo intent";signals++;}
 if(has(t,"senza export")||has(t,"no export")||has(t,"export off")||
    has(t,"niente export")){
  p.allow_export=0;p.scale_required=1;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.noise_px_x10=5;p.error_cap_mm=std::min(p.error_cap_mm,100);
  p.resolved_target_pct=std::max(p.resolved_target_pct,90);signals++;}
 if(has(t,"largo")||has(t,"wide")||has(t,"baseline ampia")){
  p.baseline_x10=std::max(p.baseline_x10,120);signals++;}
 if(has(t,"lontano")||has(t,"far")){p.distance_x10=std::max(p.distance_x10,200);signals++;}
 if(has(t,"vicino")||has(t,"near")||has(t,"intimo")){
  p.distance_x10=std::min(p.distance_x10,90);signals++;}
 double v=0;
 if(num_near(t,{"punti","points","annotazioni"},v)&&v>=6&&v<=64){p.probe_points=(int)v;signals++;}
 if(num_near(t,{"camere","cameras","fotocamere"},v)&&v>=1&&v<=9){p.cameras=(int)v;signals++;}
 if(num_near(t,{"baseline","base"},v)&&v>=0&&v<=18){p.baseline_x10=(int)std::lround(v*10);signals++;}
 if(num_near(t,{"distanza","distance"},v)&&v>=0&&v<=30){p.distance_x10=(int)std::lround(v*10);signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="rec-"+slug(p.mode+"-"+p.layout+"-"+p.reference);
 p.name=p.mode+" "+p.layout+" "+p.reference+" reconstruction";
 p.tags={p.mode,p.layout,p.reference};
 return p;
}

Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("teatro theatre arco arc segmento preciso conferma","theatre"));
 profiles_.back().id="rec-theatre-arc";profiles_.back().name="Theatre Arc Reconstruction";profiles_.back().favorite=true;
 add(generate("concerto concert linea line segmento largo","concert"));
 profiles_.back().id="rec-concert-line";profiles_.back().name="Concert Line Reconstruction";profiles_.back().locked=true;
 add(generate("studio griglia grid altezza preciso vicino","studio"));
 profiles_.back().id="rec-studio-grid";profiles_.back().name="Studio Grid Reconstruction";
 add(generate("arena orbita orbit multi lontano festival","arena"));
 profiles_.back().id="rec-arena-orbit";profiles_.back().name="Arena Orbit Reconstruction";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-theatre";templates_.back().name="Template Theatre";templates_.back().locked=false;
 log("init 4 profili reconstruction generati da descrizione");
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
 if(!validate(c,err)){return false;}profiles_.push_back(std::move(c));log("duplicate");return true;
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
  else if(op=="probe-points")c.probe_points=clampi(c.probe_points+num,6,64);
  else if(op=="resolved-target")c.resolved_target_pct=clampi(c.resolved_target_pct+num,10,100);
  else if(op=="residual-tolerance")c.residual_tolerance_pct=clampi(c.residual_tolerance_pct+num,0,100);
  else if(op=="cameras")c.cameras=clampi(c.cameras+num,1,9);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="baseline")c.baseline_x10=clampi(c.baseline_x10+num,0,180);
  else if(op=="noise")c.noise_px_x10=clampi(c.noise_px_x10+num,0,40);
  else if(op=="probe-budget")c.probe_budget_ms=clampi(c.probe_budget_ms+num,10,2000);
  else if(op=="ops-budget")c.ops_budget=clampi(c.ops_budget+num,0,8192);
  else if(op=="error-cap")c.error_cap_mm=clampi(c.error_cap_mm+num,10,1000);
  else if(op=="outlier-cap")c.outlier_cap_x10=clampi(c.outlier_cap_x10+num,0,30);
  else if(op=="references")c.references=clampi(c.references+num,0,60);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="unresolved-cap-pct")c.unresolved_cap_pct=clampi(c.unresolved_cap_pct+num,0,100);
  else if(op=="distance")c.distance_x10=clampi(c.distance_x10+num,0,300);
  else if(op=="sample")c.sample_pct=clampi(c.sample_pct+num,0,100);
  else if(op=="untested-cap")c.untested_cap=clampi(c.untested_cap+num,0,64);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="mode")c.mode=std::string(arg);
  else if(op=="layout")c.layout=std::string(arg);
  else if(op=="reference")c.reference=std::string(arg);
  else if(op=="scale-required")c.scale_required=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-export")c.allow_export=num?1:0;
  else done=false;
  if(done&&validate(c)&&!(c==*p)){*p=std::move(c);r.changed++;}
 }
 log("batch "+std::string(op));return r;
}
std::vector<Profile> Registry::search(std::string_view text,int sort_idx,bool desc,std::string_view tag,bool fav,bool locked)const{
 std::vector<Profile> o;std::string t=lower(text);
 for(auto&p:profiles_){
  if(fav&&!p.favorite){continue;}if(locked&&!p.locked)continue;
  if(!tag.empty()&&std::find(p.tags.begin(),p.tags.end(),tag)==p.tags.end())continue;
  if(!t.empty()&&lower(p.id+" "+p.name+" "+p.mode+" "+p.layout+" "+p.reference+" "+p.description+" "+p.note).find(t)==std::string::npos)continue;
  o.push_back(p);}
 if(sort_idx==0){if(desc)std::reverse(o.begin(),o.end());return o;}
 // decorate-sort: key computed once per profile (score runs the probe)
 std::vector<double> keys;keys.reserve(o.size());
 for(auto&p:o)keys.push_back(sort_idx==1?p.probe_points:sort_idx==2?p.resolved_target_pct:
  sort_idx==3?p.noise_px_x10:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.outlier_cap_x10:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo reconstruction");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.mode+"/"+p.layout+"/"+p.reference]++;
  auto m=rec_metrics(p);
  if(p.cameras<2)o.push_back(p.id+": una sola camera, triangolazione impossibile");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.resolved_pct<p.resolved_target_pct)o.push_back(p.id+": resolved sotto resolved-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom probe sotto il minimo");
  if(m.untested_pct>p.untested_cap)o.push_back(p.id+": scoperto oltre cap");
  if(p.ops_budget==0&&m.ops_generated>0)o.push_back(p.id+": ops budget zero con punti nel probe");
  if(m.unresolved_count>0)o.push_back(p.id+": punti non risolti nel probe (viste insufficienti/parallele)");
  if(p.distance_x10>200)o.push_back(p.id+": camere oltre 20m (errore cresce)");
  if(p.references==0)o.push_back(p.id+": nessun riferimento metrico (scala non ancorata)");
  if(p.outlier_cap_x10>10)o.push_back(p.id+": outlier share oltre 10%");
  if(p.error_cap_mm>500)o.push_back(p.id+": error-cap oltre 500mm");
  if(p.baseline_x10<10)o.push_back(p.id+": baseline sotto 1m (profondita debole)");
  if(p.noise_px_x10>20)o.push_back(p.id+": rumore annotazione oltre 2px");
  if(p.description.empty())o.push_back(p.id+": descrizione reconstruction assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.probe_budget_ms>100)o.push_back(p.id+": probe budget oltre 100ms");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo mode/layout/reference duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,mode,layout,reference,probe_points,resolved_target,residual_tolerance,cameras,confidence_floor,baseline_x10,noise_px_x10,probe_budget_ms,ops_budget,error_cap_mm,outlier_cap_x10,references,confidence,resolved,ops_generated,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.mode<<","<<p.layout<<","<<p.reference<<","<<p.probe_points<<","<<p.resolved_target_pct<<","<<p.residual_tolerance_pct<<","<<p.cameras<<","<<p.confidence_floor_pct<<","<<p.baseline_x10<<","<<p.noise_px_x10<<","<<p.probe_budget_ms<<","<<p.ops_budget<<","<<p.error_cap_mm<<","<<p.outlier_cap_x10<<","<<p.references<<","<<p.confidence_pct<<","<<s.resolved_pct<<","<<s.ops_generated<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Metric reconstruction (S17.07, synthetic annotated points, TX OFF)\n\n| id | name | mode | layout | resolved | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.mode<<" | "<<p.layout<<" | "<<s.resolved_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili reconstruction: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.mode<<"/"<<p.layout<<"/"<<p.reference<<" ] probePoints "<<p.probe_points<<" resolvedTarget "<<p.resolved_target_pct<<"% outlierCapX10 "<<p.outlier_cap_x10<<" resolved "<<s.resolved_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.mode<<"|"<<p.layout<<"|"<<p.reference
  <<"|"<<p.probe_points<<"|"<<p.resolved_target_pct<<"|"<<p.residual_tolerance_pct<<"|"<<p.cameras<<"|"<<p.confidence_floor_pct
  <<"|"<<p.baseline_x10<<"|"<<p.noise_px_x10<<"|"<<p.probe_budget_ms<<"|"<<p.ops_budget<<"|"<<p.error_cap_mm
  <<"|"<<p.outlier_cap_x10<<"|"<<p.references<<"|"<<p.confidence_pct<<"|"<<p.unresolved_cap_pct<<"|"<<p.distance_x10
  <<"|"<<p.sample_pct<<"|"<<p.min_headroom_pct<<"|"<<p.untested_cap<<"|"<<p.scale_required
  <<"|"<<p.confirm_required<<"|"<<p.allow_export<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.mode=t[3];p.layout=t[4];p.reference=t[5];
  p.probe_points=std::stoi(t[6]);p.resolved_target_pct=std::stoi(t[7]);p.residual_tolerance_pct=std::stoi(t[8]);
  p.cameras=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.baseline_x10=std::stoi(t[11]);
  if(v1){p.noise_px_x10=10;p.probe_budget_ms=16;p.ops_budget=4096;p.error_cap_mm=150;
   p.outlier_cap_x10=0;p.references=3;p.confidence_pct=80;p.unresolved_cap_pct=20;p.distance_x10=140;
   p.sample_pct=100;p.min_headroom_pct=10;p.untested_cap=16;p.scale_required=1;
   p.confirm_required=1;p.allow_export=1;p.output_enabled=0;}
  else{p.noise_px_x10=std::stoi(t[12]);p.probe_budget_ms=std::stoi(t[13]);
   p.ops_budget=std::stoi(t[14]);p.error_cap_mm=std::stoi(t[15]);
   p.outlier_cap_x10=std::stoi(t[16]);p.references=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.unresolved_cap_pct=std::stoi(t[19]);
   p.distance_x10=std::stoi(t[20]);p.sample_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.untested_cap=std::stoi(t[23]);
   p.scale_required=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_export=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-RECDEPTH-2\ntxOff=1\nintentOnly=1\nreconOnly=1\nmodelOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-RECDEPTH-2"&&lines[0]!="LUMEN-RECDEPTH-1")){
  if(err){*err="header codec non valido";}return false;}
 bool v1=lines[0]=="LUMEN-RECDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("reconOnly=",0)==0||l.rfind("modelOnly=",0)==0)continue;
  if(l.rfind("P|",0)==0){Profile p;if(!parse_line(l,p,v1)){if(err)*err="riga profilo corrotta";return false;}np.push_back(std::move(p));}
  else if(l.rfind("T|",0)==0){Profile p;if(!parse_line("P"+l.substr(1),p,v1)){if(err)*err="riga template corrotta";return false;}nt.push_back(std::move(p));}
  else if(l.rfind("S|",0)==0){auto t=split_raw(l,'|');if(t.size()<3){if(err)*err="saved search corrotta";return false;}ns.emplace_back(unesc(t[1]),unesc(t[2]));}
  else if(l.rfind("X|",0)==0)nx.push_back(unesc(l.substr(2)));
  else{if(err)*err="riga sconosciuta nel codec";return false;}}
 profiles_=std::move(np);templates_=std::move(nt);saved_=std::move(ns);teach_excluded_=std::move(nx);
 log("decode");return true;
}
bool Registry::import_strategy(std::string_view data,int strategy,std::string* err,BatchResult* counts){
 Registry tmp;if(!tmp.decode(data,err))return false;
 BatchResult r;
 for(auto&p:tmp.profiles_){
  auto* e=find_mut(p.id);
  if(!e){profiles_.push_back(p);r.changed++;continue;}
  if(strategy==0){r.missing++;continue;}               // reject
  if(strategy==1){r.missing++;continue;}               // skip existing
  if(strategy==2){if(e->locked){r.skipped_locked++;continue;}*e=p;r.changed++;}  // replace unlocked
  else if(strategy==3){Profile c=p;c.id=p.id+"-imp";int k=2;while(find(c.id))c.id=p.id+"-imp"+std::to_string(k++);
   c.locked=false;profiles_.push_back(std::move(c));r.changed++;}               // rename incoming
  else{if(err)*err="layout non valida";return false;}}
 if(counts){*counts=r;}log("import strategy "+std::to_string(strategy));return true;
}
bool Registry::add_template_from(std::string_view pid,std::string tid,std::string name,std::string* err){
 auto*p=find(pid);if(!p){if(err)*err="non trovato";return false;}
 for(auto&t:templates_)if(t.id==tid){if(err)*err="template gia esistente";return false;}
 Profile c=*p;c.id=tid;c.name=name.empty()?p->name:name;c.locked=false;
 if(!validate(c,err)){return false;}templates_.push_back(std::move(c));log("tpl-add");return true;
}
bool Registry::rename_template(std::string_view tid,std::string name,std::string* err){
 for(auto&t:templates_)if(t.id==tid){if(name.empty()){if(err)*err="nome vuoto";return false;}t.name=std::move(name);log("tpl-rename");return true;}
 if(err){*err="template non trovato";}return false;
}
bool Registry::remove_template(std::string_view tid,std::string* err){
 size_t n=templates_.size();
 templates_.erase(std::remove_if(templates_.begin(),templates_.end(),[&](auto&t){return t.id==tid;}),templates_.end());
 if(templates_.size()==n){if(err){*err="template non trovato";}return false;}log("tpl-remove");return true;
}
bool Registry::instantiate_template(std::string_view tid,std::string id,std::string name,std::string* err){
 for(auto&t:templates_)if(t.id==tid){if(find(id)){if(err)*err="id gia esistente";return false;}
  Profile c=t;c.id=id;c.name=name.empty()?t.name:name;c.locked=false;
  if(!validate(c,err)){return false;}profiles_.push_back(std::move(c));log("tpl-inst");return true;}
 if(err){*err="template non trovato";}return false;
}
bool Registry::save_search(std::string name,std::string query,std::string* err){
 if(name.empty()){if(err)*err="nome ricerca vuoto";return false;}
 for(auto&[n,q]:saved_)if(n==name){q=query;log("saved-save");return true;}
 saved_.emplace_back(std::move(name),std::move(query));log("saved-save");return true;
}
std::optional<std::string> Registry::saved_search(std::string_view name)const{
 for(auto&[n,q]:saved_){if(n==name){return q;}}return std::nullopt;}
bool Registry::delete_saved_search(std::string_view name){
 size_t n=saved_.size();saved_.erase(std::remove_if(saved_.begin(),saved_.end(),[&](auto&s){return s.first==name;}),saved_.end());
 return saved_.size()!=n;
}
std::vector<std::string> Registry::saved_search_names()const{
 std::vector<std::string>o;for(auto&[n,q]:saved_)o.push_back(n);return o;}
std::string Registry::ai_read()const{
 std::ostringstream o;o<<"recdepth: "<<profiles_.size()<<" profili reconstruction (probe stagecapture triangulate/estimateScale/reconstruct, punti sintetici), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.mode<<"/"<<p.layout<<" resolvedTarget "<<p.resolved_target_pct
  <<"% baselineX10 "<<p.baseline_x10<<" resolved "<<s.resolved_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view mode,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string desc=std::string(mode)+" "+std::string(tags);
 if(energy>=75)desc+=" largo preciso";
 else if(energy>0&&energy<=30)desc+=" vicino conferma";
 Profile g=generate(desc,mode);
 std::string base=g.id;int k=1;
 auto excluded=[&](const Profile&p){std::string sig=p.mode+"/"+p.layout+"/"+p.reference;
  return std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end();};
 if(excluded(g)){ // variant edit: tighten deterministically, never loosen safety
  g.reference=g.reference=="height"?"segment":"height";
  g.resolved_target_pct=clampi(g.resolved_target_pct+10,10,100);
  g.id="rec-"+slug(g.mode+"-"+g.layout+"-tight");base=g.id;}
 while(find(g.id))g.id=base+"-"+std::to_string(++k);
 if(fav_only){bool any=false;for(auto&p:profiles_)if(p.favorite)any=true;
  if(!any){if(err)*err="nessun preferito come riferimento";return std::nullopt;}}
 Proposal pr;pr.profile=g;pr.mode=std::string(mode);
 pr.score=stats(g).score/100.0;
 pr.rationale="generato da descrizione '"+desc+"': mode "+g.mode+", layout "+g.layout+
  ", reference "+g.reference+", confidenza "+std::to_string(g.confidence_pct)+"%";
 return pr;
}
std::string Registry::preview(const Proposal& p)const{
 auto s=stats(p.profile);auto m=rec_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima reconstruction "<<p.profile.name<<" ["<<p.profile.mode<<"/"<<p.profile.layout<<"/"<<p.profile.reference
  <<"] outlierCapX10 "<<p.profile.outlier_cap_x10<<" probePoints "<<p.profile.probe_points
  <<" resolved "<<m.resolved_pct<<"% opsGenerated "<<m.ops_generated
  <<" resolvedClean "<<m.resolved_clean<<" untested_pct "<<m.untested_pct
  <<" pointsUsed "<<m.points_used<<" headroom "<<m.eff_headroom_pct
  <<"% falseResolved "<<m.false_resolved<<" layout "<<m.layout_name
  <<" checksum "<<m.checksum<<" reference "<<m.reference_kind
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
 std::string sig=p.profile.mode+"/"+p.profile.layout+"/"+p.profile.reference;
 if(verdict=="reject"){if(std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)==teach_excluded_.end()){
   teach_excluded_.push_back(sig);}log("teach reject");return true;}
 if(verdict=="accept"){teach_excluded_.erase(std::remove(teach_excluded_.begin(),teach_excluded_.end(),sig),teach_excluded_.end());
  log("teach accept");return true;}
 if(verdict=="edit"){ // teach edit: tighten layout, record as excluded signature variant
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)==teach_excluded_.end()){
   teach_excluded_.push_back(sig);}log("teach edit");return true;}
 if(err){*err="verdict non valido (accept|reject|edit)";}return false;
}
std::string Registry::explain(const Proposal& p)const{
 return "Explain: "+p.rationale+"; score "+std::to_string(p.score)+
  "; probe stagecapture project/ray/triangulate/estimateScale/reconstruct su punti sintetici con verita nota (nessuna camera/foto/CV reale, mai dati rigging), profilo mai applicato a Stage Designer/ShowEngine, confirm richiesto, output OFF; apply scrive solo nel registry (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=rec_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.untested_pct>p->untested_cap){if(err)*err="stage rifiutato: scoperto oltre cap";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/error-cap/resolved-target";return false;}
 if(m.resolved_pct<p->resolved_target_pct){if(err)*err="stage rifiutato: resolved sotto resolved-target";return false;}
 if(p->cameras<2){if(err)*err="stage rifiutato: servono >=2 camere";return false;}
 if(p->references<1){if(err)*err="stage rifiutato: nessun riferimento metrico";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:rec:"+p->id+":reference"+p->reference+":txOff";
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
  o+="\",\"mode\":\"";o+=p.mode;o+="\",\"layout\":\"";o+=p.layout;
  o+="\",\"reference\":\"";o+=p.reference;o+="\",\"description\":\"";json_esc_into(o,p.description);
  int n=std::snprintf(buf,sizeof(buf),
   "\",\"probePoints\":%d,\"resolvedTargetPct\":%d,\"residualTolerancePct\":%d,\"cameras\":%d,"
   "\"confidenceFloorPct\":%d,\"baselineX10\":%d,\"noisePxX10\":%d,\"probeBudgetMs\":%d,"
   "\"opsBudget\":%d,\"errorCapMm\":%d,\"outlierCapX10\":%d,\"references\":%d,"
   "\"confidencePct\":%d,\"unresolvedCapPct\":%d,\"distanceX10\":%d,\"samplePct\":%d,"
   "\"minHeadroomPct\":%d,\"untestedCap\":%d,\"scaleRequired\":%d,\"confirmRequired\":%d,"
   "\"allowExport\":%d,\"resolvedPct\":%d,\"opsGenerated\":%d,\"violations\":%d,",
   p.probe_points,p.resolved_target_pct,p.residual_tolerance_pct,p.cameras,
   p.confidence_floor_pct,p.baseline_x10,p.noise_px_x10,p.probe_budget_ms,
   p.ops_budget,p.error_cap_mm,p.outlier_cap_x10,p.references,
   p.confidence_pct,p.unresolved_cap_pct,p.distance_x10,p.sample_pct,
   p.min_headroom_pct,p.untested_cap,p.scale_required,p.confirm_required,
   p.allow_export,s.resolved_pct,s.ops_generated,s.violations);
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
} // namespace lumen::recdepth

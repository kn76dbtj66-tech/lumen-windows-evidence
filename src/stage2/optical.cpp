// stage2 optical approximations — see optical.hpp. Not photometry.
#include "lumen/stage2/optical.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace lumen::stage2 {
using modules::clampd; using modules::clamp01; using modules::deg2rad; using modules::kPi;
using modules::lerp; using modules::rad2deg;
static Vec3 cross(Vec3 a,Vec3 b){return{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
static double smoothstep(double e0,double e1,double x){
  double t=clamp01((x-e0)/std::max(1e-12,e1-e0)); return t*t*(3-2*t); }

// ------------------------------------------------------------------ shadow
Occluder Occluder::aabb(Aabb b,double op){ Occluder o;o.shape=Shape::Aabb;o.box=b;o.opacity=clamp01(op);return o; }
Occluder Occluder::sphere(Vec3 c,double r,double op){ Occluder o;o.shape=Shape::Sphere;o.center=c;o.radiusM=std::max(0.0,r);o.opacity=clamp01(op);return o; }
std::optional<double> segmentOccluderHit(Vec3 from,Vec3 to,const Occluder& o){
  Vec3 d=to-from;
  if(o.shape==Occluder::Shape::Sphere){
    Vec3 oc=from-o.center; double a=d.dot(d); if(a<1e-12) return std::nullopt;
    double b=2*oc.dot(d), c=oc.dot(oc)-o.radiusM*o.radiusM;
    double disc=b*b-4*a*c; if(disc<0) return std::nullopt;
    double t=(-b-std::sqrt(disc))/(2*a);
    if(t>1e-4&&t<1-1e-4) return t;
    double t2=(-b+std::sqrt(disc))/(2*a); // from inside sphere
    if(t<=1e-4&&t2>1e-4&&t2<1-1e-4) return 0.0;
    return std::nullopt;
  }
  if(!o.box.valid) return std::nullopt;
  double tmin=0,tmax=1;
  const double f[3]={from.x,from.y,from.z}, dd[3]={d.x,d.y,d.z};
  const double mn[3]={o.box.min.x,o.box.min.y,o.box.min.z}, mx[3]={o.box.max.x,o.box.max.y,o.box.max.z};
  for(int i=0;i<3;++i){
    if(std::abs(dd[i])<1e-12){ if(f[i]<mn[i]||f[i]>mx[i]) return std::nullopt; continue; }
    double t1=(mn[i]-f[i])/dd[i], t2=(mx[i]-f[i])/dd[i];
    if(t1>t2) std::swap(t1,t2);
    tmin=std::max(tmin,t1); tmax=std::min(tmax,t2);
    if(tmin>tmax) return std::nullopt;
  }
  if(tmax<=1e-4||tmin>=1-1e-4) return std::nullopt;
  return std::max(0.0,tmin);
}
double shadowTransmittance(Vec3 from,Vec3 to,const std::vector<Occluder>& occ){
  double tr=1.0;
  for(auto& o:occ) if(segmentOccluderHit(from,to,o)) tr*=1.0-clamp01(o.opacity);
  return clamp01(tr);
}
double softShadowTransmittance(Vec3 from,Vec3 to,const std::vector<Occluder>& occ,
                               double sourceRadiusM,int samples){
  if(occ.empty()||sourceRadiusM<=0||samples<=1) return shadowTransmittance(from,to,occ);
  Vec3 dir=(to-from).normalized();
  Vec3 u=cross(dir,{0,1,0}); if(u.length()<1e-6)u={1,0,0}; u=u.normalized();
  Vec3 v=cross(dir,u);
  double sum=shadowTransmittance(from,to,occ); int n=1;
  int ring=std::max(1,samples-1);
  for(int i=0;i<ring;++i){ double a=2*kPi*i/ring;
    Vec3 src=from+u*(std::cos(a)*sourceRadiusM)+v*(std::sin(a)*sourceRadiusM);
    sum+=shadowTransmittance(src,to,occ); ++n; }
  return clamp01(sum/n);
}

// -------------------------------------------------------------------- gobo
const char* toString(GoboPattern p){
  switch(p){case GoboPattern::Open:return "open";case GoboPattern::Dots:return "dots";
  case GoboPattern::Breakup:return "breakup";case GoboPattern::Lines:return "lines";
  case GoboPattern::Grid:return "grid";case GoboPattern::Star:return "star";
  case GoboPattern::Rings:return "rings";case GoboPattern::Triangles:return "triangles";
  case GoboPattern::Leaves:return "leaves";} return "open";
}
static std::uint32_t hash32(std::uint32_t x){ x^=x>>16;x*=0x7feb352d;x^=x>>15;x*=0x846ca68b;x^=x>>16;return x; }
static double valueNoise(double x,double y,std::uint32_t seed){
  int ix=(int)std::floor(x), iy=(int)std::floor(y);
  double fx=x-ix, fy=y-iy; double sx=fx*fx*(3-2*fx), sy=fy*fy*(3-2*fy);
  auto h=[&](int a,int b){ return (hash32(seed^((std::uint32_t)(a*374761393+b*668265263)))&0xffff)/65535.0; };
  return lerp(lerp(h(ix,iy),h(ix+1,iy),sx), lerp(h(ix,iy+1),h(ix+1,iy+1),sx), sy);
}
GoboTexture generateGobo(GoboPattern p,int size,std::uint32_t seed){
  GoboTexture tex; tex.size=std::clamp(size,8,1024); tex.pattern=p;
  tex.texels.assign((size_t)tex.size*tex.size,0.0f);
  // deterministic blob centres for dots/leaves
  struct Blob{double x,y,r;}; std::vector<Blob> blobs;
  for(int i=0;i<40;++i){ std::uint32_t h=hash32(seed*2654435761u+i*40503u);
    double a=(h&0xffff)/65535.0*2*kPi, rr=std::sqrt(((h>>16)&0xffff)/65535.0)*0.85;
    blobs.push_back({std::cos(a)*rr,std::sin(a)*rr,0.08+((h>>8)&0xff)/255.0*0.16}); }
  long lit=0;
  for(int y=0;y<tex.size;++y) for(int x=0;x<tex.size;++x){
    double u=2.0*(x+0.5)/tex.size-1, v=2.0*(y+0.5)/tex.size-1;
    double r=std::hypot(u,v); double val=0;
    if(r<=1.0){
      double ang=std::atan2(v,u);
      switch(p){
        case GoboPattern::Open: val=1; break;
        case GoboPattern::Dots: case GoboPattern::Leaves:
          for(auto& b:blobs){ double d=std::hypot(u-b.x,v-b.y);
            double rr=p==GoboPattern::Leaves? b.r*(0.7+0.5*std::sin(ang*3+b.x*9)) : b.r;
            val=std::max(val,1.0-smoothstep(rr*0.75,rr,d)); } break;
        case GoboPattern::Breakup: {
          double n=0.55*valueNoise(u*3+5,v*3+5,seed)+0.3*valueNoise(u*7+9,v*7+9,seed^0x9e37)
                  +0.15*valueNoise(u*15,v*15,seed^0x51f7);
          val=smoothstep(0.42,0.62,n); break; }
        case GoboPattern::Lines: val=std::fmod(std::abs(u*4),1.0)<0.5?1.0:0.08; break;
        case GoboPattern::Grid: val=(std::fmod(std::abs(u*4),1.0)<0.18||std::fmod(std::abs(v*4),1.0)<0.18)?1.0:0.05; break;
        case GoboPattern::Star: {
          double starR=0.55+0.38*std::pow(std::abs(std::cos(ang*2.5)),0.7);
          val=1.0-smoothstep(starR-0.03,starR+0.03,r); break; }
        case GoboPattern::Rings: val=std::fmod(r*5,1.0)<0.55?1.0:0.05; break;
        case GoboPattern::Triangles: {
          double a=std::fmod(ang+ kPi, 2*kPi/6); double tri=std::abs(a-kPi/6);
          val=(r<0.9 && tri>0.18 && std::fmod(r*4,1.0)<0.7)?1.0:0.05; break; }
      }
      val*=1.0-smoothstep(0.97,1.0,r); // disc edge
    }
    tex.texels[(size_t)y*tex.size+x]=(float)clamp01(val);
    if(val>0.5) ++lit;
  }
  tex.coverage=(double)lit/tex.texels.size();
  return tex;
}
double sampleGobo(const GoboTexture& tex,double u,double v,double rotationDeg,double softness01){
  if(tex.size<=0) return 1.0;
  double cr=std::cos(deg2rad(rotationDeg)), sr=std::sin(deg2rad(rotationDeg));
  double ru=u*cr-v*sr, rv=u*sr+v*cr;
  if(std::hypot(ru,rv)>1.0) return 0.0;
  auto bilinear=[&](double uu,double vv){
    double fx=clampd((uu+1)/2*tex.size-0.5,0,tex.size-1.001);
    double fy=clampd((vv+1)/2*tex.size-0.5,0,tex.size-1.001);
    int x=(int)fx,y=(int)fy; double tx=fx-x,ty=fy-y;
    return lerp(lerp(tex.at(x,y),tex.at(x+1,y),tx),lerp(tex.at(x,y+1),tex.at(x+1,y+1),tx),ty);
  };
  double base=bilinear(ru,rv);
  double soft=clamp01(softness01); if(soft<=0) return base;
  double d=0.02+0.10*soft, sum=base; int n=1;
  for(double du:{-d,d}) for(double dv:{-d,d}){ sum+=bilinear(ru+du,rv+dv); ++n; }
  return lerp(base,sum/n,soft);
}
double goboModulation(const BeamSource& s,Vec3 point,const GoboTexture& tex){
  Vec3 dir=s.direction.normalized(); Vec3 rel=point-s.position;
  double along=rel.dot(dir); if(along<=0) return 0;
  Vec3 u=cross(dir,{0,1,0}); if(u.length()<1e-6)u={1,0,0}; u=u.normalized();
  Vec3 v=cross(dir,u);
  double radius=along*std::tan(deg2rad(std::max(0.5,s.fieldAngleDeg/2)));
  if(radius<1e-9) return 0;
  return sampleGobo(tex, rel.dot(u)/radius, rel.dot(v)/radius, s.goboRotationDeg);
}

// ------------------------------------------------------------------- prism
std::vector<SubBeam> prismSplit(Vec3 axisDir,int facets,double spreadDeg,double rotationDeg,ColorRgb color){
  Vec3 axis=axisDir.normalized(); if(axis.length()<1e-9) axis={0,-1,0};
  if(facets<=1) return {{axis,1.0,color,0}};
  facets=std::clamp(facets,2,32);
  Vec3 u=cross(axis,{0,1,0}); if(u.length()<1e-6)u={1,0,0}; u=u.normalized();
  Vec3 v=cross(axis,u);
  double spread=deg2rad(clampd(spreadDeg,0,45));
  std::vector<SubBeam> out;
  for(int i=0;i<facets;++i){
    double a=deg2rad(rotationDeg)+2*kPi*i/facets;
    Vec3 dir=(axis*std::cos(spread)+(u*std::cos(a)+v*std::sin(a))*std::sin(spread)).normalized();
    out.push_back({dir,1.0/facets,color,i});
  }
  return out;
}
std::vector<BeamSource> expandPrism(const BeamSource& s){
  if(s.prismFacets<=1) return {s};
  std::vector<BeamSource> out;
  for(auto& sub:prismSplit(s.direction,s.prismFacets,s.prismSpreadDeg,s.prismRotationDeg,s.color)){
    BeamSource b=s; b.direction=sub.direction; b.intensity=s.intensity*sub.intensityScale;
    b.prismFacets=0; out.push_back(b);
  }
  return out;
}

// -------------------------------------------------------------- illumination
// Perf (M16.03): sources are prepared ONCE per call (prism expansion,
// normalized direction, cone cos-thresholds, gobo basis/textures) and the
// per-cell/per-source inner loop is allocation-free with a cosine reject
// instead of acos(). Accumulation order per cell is unchanged, so results
// match the previous implementation up to last-ulp cone-edge rounding.
namespace {
struct PreparedSource {
  Vec3 position, dir;             // dir normalized (zero stays zero)
  double beamHalf = 0, fieldHalf = 0;
  double cosBeam = 1, cosField = 1, cosField2 = 1; // reject tests without acos()/sqrt()
  double intensity = 0;
  ColorRgb color;
  int goboIdx = -1;               // 0..8, -1 = open
  Vec3 goboU, goboV;              // beam-disc basis (gobo only)
  double goboTan = 0;             // tan(field half-angle) for disc radius
  double goboCos = 1, goboSin = 0;
};
struct PreparedSources {
  std::vector<PreparedSource> list;
  std::array<std::optional<GoboTexture>, 9> gobos;
};
PreparedSources prepareSources(const std::vector<BeamSource>& sources) {
  PreparedSources out;
  out.list.reserve(sources.size());
  const auto add = [&](const BeamSource& s) {
    if (s.intensity <= 0) return;
    PreparedSource ps;
    ps.position = s.position;
    ps.dir = s.direction.normalized();
    ps.beamHalf = std::max(0.1, s.beamAngleDeg / 2);
    ps.fieldHalf = std::max(ps.beamHalf, s.fieldAngleDeg / 2);
    ps.cosBeam = std::cos(deg2rad(std::min(ps.beamHalf, 180.0)));
    ps.cosField = ps.fieldHalf >= 180.0 ? -2.0 : std::cos(deg2rad(ps.fieldHalf));
    ps.cosField2 = ps.cosField * ps.cosField;
    ps.intensity = s.intensity;
    ps.color = s.color;
    if (s.goboIndex >= 0) {
      ps.goboIdx = s.goboIndex % 9;
      if (!out.gobos[ps.goboIdx])
        out.gobos[ps.goboIdx] = generateGobo((GoboPattern)ps.goboIdx, 96, 7);
      Vec3 u = cross(ps.dir, {0, 1, 0});
      if (u.length() < 1e-6) u = {1, 0, 0};
      ps.goboU = u.normalized();
      ps.goboV = cross(ps.dir, ps.goboU);
      ps.goboTan = std::tan(deg2rad(std::max(0.5, s.fieldAngleDeg / 2)));
      ps.goboCos = std::cos(deg2rad(s.goboRotationDeg));
      ps.goboSin = std::sin(deg2rad(s.goboRotationDeg));
    }
    out.list.push_back(ps);
  };
  for (const auto& s0 : sources) {
    if (s0.prismFacets <= 1) add(s0); // no vector allocation for the common case
    else for (const auto& s : expandPrism(s0)) add(s);
  }
  return out;
}
// sampleGobo with softness 0 and precomputed rotation (same math).
double sampleGoboPrepared(const GoboTexture& tex, double u, double v, double cr, double sr) {
  if (tex.size <= 0) return 1.0;
  const double ru = u * cr - v * sr, rv = u * sr + v * cr;
  if (std::hypot(ru, rv) > 1.0) return 0.0;
  const double fx = clampd((ru + 1) / 2 * tex.size - 0.5, 0, tex.size - 1.001);
  const double fy = clampd((rv + 1) / 2 * tex.size - 0.5, 0, tex.size - 1.001);
  const int x = (int)fx, y = (int)fy;
  const double tx = fx - x, ty = fy - y;
  return lerp(lerp(tex.at(x, y), tex.at(x + 1, y), tx),
              lerp(tex.at(x, y + 1), tex.at(x + 1, y + 1), tx), ty);
}
// Add one prepared source's contribution at a point (exact per-pair test;
// spatial culling in computeSurfaceGrid only skips pairs this would reject).
void addContribution(ColorRgb& acc, Vec3 point, Vec3 n, const PreparedSource& s,
                     const PreparedSources& prep, const std::vector<Occluder>& occ, bool soft) {
    const Vec3 toPoint = point - s.position;
    const double dist2 = toPoint.dot(toPoint);
    if (dist2 < 0.05 * 0.05) return; // dist < 0.05
    // Cone reject on squared cosines: no sqrt/division for the (majority)
    // of pairs outside the field cone. cosAng < cosField, sign-aware.
    const double dotDir = s.dir.dot(toPoint);
    if (s.cosField >= 0) {
      if (dotDir <= 0 || dotDir * dotDir < s.cosField2 * dist2) return;
    } else if (dotDir < 0 && dotDir * dotDir > s.cosField2 * dist2) {
      return;
    }
    const double dist = std::sqrt(dist2);
    const Vec3 toDir = toPoint * (1.0 / dist);
    const double cosAng = clampd(dotDir / dist, -1, 1);
    // 1.0 inside beam cone, cosine-ish falloff to ~0.1 at field edge;
    // acos() only in the falloff band, not for every source/cell pair.
    double cone = 1.0;
    if (cosAng < s.cosBeam) {
      const double angDeg = rad2deg(std::acos(cosAng));
      cone = lerp(1.0, 0.1, smoothstep(s.beamHalf, s.fieldHalf, angDeg));
    }
    const double cosInc = std::max(0.0, n.dot(toDir * (-1.0)));
    if (cosInc <= 0) return;
    const double shadow = occ.empty() ? 1.0
        : (soft ? softShadowTransmittance(s.position, point, occ)
                : shadowTransmittance(s.position, point, occ));
    if (shadow <= 0) return;
    double gobo = 1.0;
    if (s.goboIdx >= 0) {
      const double along = toPoint.dot(s.dir);
      const double radius = along * s.goboTan;
      if (along <= 0 || radius < 1e-9) return; // gobo modulation 0
      gobo = sampleGoboPrepared(*prep.gobos[s.goboIdx], toPoint.dot(s.goboU) / radius,
                                toPoint.dot(s.goboV) / radius, s.goboCos, s.goboSin);
      if (gobo == 0.0) return;
    }
    const double k = s.intensity * cone * cosInc * (1.0 / dist2) * shadow * gobo;
    acc = acc + s.color * k;
}
ColorRgb illuminatePrepared(Vec3 point, Vec3 normal, const PreparedSources& prep,
                            const std::vector<Occluder>& occ, bool soft) {
  ColorRgb acc{0, 0, 0};
  const Vec3 n = normal.normalized();
  for (const auto& s : prep.list) addContribution(acc, point, n, s, prep, occ, soft);
  return acc;
}
} // namespace
ColorRgb illuminatePoint(Vec3 point,Vec3 normal,const std::vector<BeamSource>& sources,
                         const std::vector<Occluder>& occ){
  return illuminatePrepared(point, normal, prepareSources(sources), occ, false);
}
Vec3 IlluminationGrid::cellCenter(const SurfacePlane& p,int x,int y) const {
  double fu=nx<=1?0.5:(x+0.5)/nx, fv=ny<=1?0.5:(y+0.5)/ny;
  return p.origin+p.uAxis.normalized()*((fu-0.5)*p.widthM)
                  +p.vAxis.normalized()*((fv-0.5)*p.depthM);
}
IlluminationGrid computeSurfaceGrid(const SurfacePlane& plane,int nx,int ny,
    const std::vector<BeamSource>& sources,const std::vector<Occluder>& occ,bool soft){
  IlluminationGrid g; g.nx=std::clamp(nx,1,1024); g.ny=std::clamp(ny,1,1024);
  g.cells.assign((size_t)g.nx*g.ny, ColorRgb{0,0,0});
  g.luminance.resize((size_t)g.nx*g.ny);
  const PreparedSources prep = prepareSources(sources);
  const Vec3 uN = plane.uAxis.normalized(), vN = plane.vAxis.normalized();
  const Vec3 n = plane.normal.normalized();
  // Cell-centre coordinates along u: X(x) = x0 + step*x (same centres as
  // cellCenter()); rows share a base point.
  const double stepX = g.nx<=1 ? 0.0 : plane.widthM/g.nx;
  const double x0 = ((g.nx<=1?0.5:0.5/g.nx)-0.5)*plane.widthM;
  const double xMin = x0, xMax = x0 + stepX*(g.nx-1);
  std::vector<Vec3> rowBase((size_t)g.ny);
  for(int y=0;y<g.ny;++y){
    const double fv=g.ny<=1?0.5:(y+0.5)/g.ny;
    rowBase[(size_t)y] = plane.origin + vN*((fv-0.5)*plane.depthM);
  }
  // Source-major accumulation: each cell still receives contributions in
  // source order, so floating-point sums match the cell-major loop.
  // Culling: for field half-angle < 90 deg, cells in a row that can lie in
  // the cone satisfy a quadratic inequality in X; only that X interval
  // (plus one cell of margin) is visited, and addContribution re-tests
  // every visited pair exactly. Wide/zero-direction sources visit all.
  const double q2 = uN.dot(uN);
  for (const auto& s : prep.list) {
    const double d1 = s.dir.dot(uN);
    const bool cull = s.cosField > 0 && stepX > 0.0;
    for(int y=0;y<g.ny;++y){
      int ranges[2][2] = {{0, g.nx-1}, {1, 0}};
      int rangeCount = 1;
      if (cull) {
        rangeCount = 0;
        const Vec3 w = rowBase[(size_t)y] - s.position;
        const double d0 = s.dir.dot(w), q1 = w.dot(uN), q0 = w.dot(w);
        const double A = d1*d1 - s.cosField2*q2;
        const double B = 2.0*(d0*d1 - s.cosField2*q1);
        const double C = d0*d0 - s.cosField2*q0;
        // Intervals where A X^2 + B X + C >= 0 (cone), as [lo,hi] pairs.
        double iv[2][2]; int ivCount = 0;
        const double INF = 1e100;
        if (A == 0.0) {
          if (B > 0) { iv[0][0]=-C/B; iv[0][1]=INF; ivCount=1; }
          else if (B < 0) { iv[0][0]=-INF; iv[0][1]=-C/B; ivCount=1; }
          else if (C >= 0) { iv[0][0]=-INF; iv[0][1]=INF; ivCount=1; }
        } else {
          const double disc = B*B - 4.0*A*C;
          if (disc < 0) {
            if (A > 0) { iv[0][0]=-INF; iv[0][1]=INF; ivCount=1; }
          } else {
            const double sq = std::sqrt(disc);
            const double r1 = (-B-sq)/(2.0*A), r2 = (-B+sq)/(2.0*A);
            const double lo = std::min(r1,r2), hi = std::max(r1,r2);
            if (A > 0) { iv[0][0]=-INF; iv[0][1]=lo; iv[1][0]=hi; iv[1][1]=INF; ivCount=2; }
            else { iv[0][0]=lo; iv[0][1]=hi; ivCount=1; }
          }
        }
        for(int i=0;i<ivCount;++i){
          double lo = std::max(iv[i][0], xMin), hi = std::min(iv[i][1], xMax);
          // dotDir = d0 + d1 X must be > 0 inside a <90 deg cone.
          if (d1 > 0) lo = std::max(lo, -d0/d1);
          else if (d1 < 0) hi = std::min(hi, -d0/d1);
          else if (d0 <= 0) continue;
          if (lo > hi) continue;
          const int xa = std::max(0, (int)std::floor((lo-x0)/stepX)-1);
          const int xb = std::min(g.nx-1, (int)std::ceil((hi-x0)/stepX)+1);
          if (xa <= xb) { ranges[rangeCount][0]=xa; ranges[rangeCount][1]=xb; ++rangeCount; }
        }
        // Merge overlapping/adjacent ranges (A>0 two-ray case) so no cell
        // is visited twice for one source.
        if (rangeCount == 2 && ranges[1][0] <= ranges[0][1]+1) {
          ranges[0][1] = std::max(ranges[0][1], ranges[1][1]);
          rangeCount = 1;
        }
      }
      for(int r=0;r<rangeCount;++r)
        for(int x=ranges[r][0];x<=ranges[r][1];++x){
          const Vec3 c = rowBase[(size_t)y] + uN*(x0+stepX*x);
          addContribution(g.cells[(size_t)y*g.nx+x], c, n, s, prep, occ, soft);
        }
    }
  }
  double sum=0,minLit=1e18; long lit=0;
  for(size_t i=0;i<g.cells.size();++i){
    const ColorRgb col = g.cells[i];
    double lum=0.2126*col.r+0.7152*col.g+0.0722*col.b;
    g.luminance[i]=lum; sum+=lum;
    if(lum>g.maxLum){g.maxLum=lum;g.hotspotIndex=(int)i;}
    if(lum>1e-6){++lit;minLit=std::min(minLit,lum);}
  }
  g.meanLum=sum/g.cells.size(); g.litFraction=(double)lit/g.cells.size();
  g.minLitLum=lit?minLit:0;
  double litMean=lit?sum/lit:0;
  g.uniformity=litMean>0?clamp01(g.minLitLum/litMean):0;
  return g;
}

// ------------------------------------------------------------ post / tonemap
double luminance(ColorRgb c){ return 0.2126*c.r+0.7152*c.g+0.0722*c.b; }
ColorRgb applyExposure(ColorRgb hdr,double ev){ return hdr*std::pow(2.0,clampd(ev,-10,10)); }
double tonemapScalar(double x,TonemapCurve c){
  x=std::max(0.0,x);
  switch(c){
    case TonemapCurve::None: return x;
    case TonemapCurve::Reinhard: return x/(1+x);
    case TonemapCurve::Exponential: return 1-std::exp(-x);
    case TonemapCurve::AcesApprox: { // Narkowicz fit
      return clamp01(x*(2.51*x+0.03)/(x*(2.43*x+0.59)+0.14)); }
    case TonemapCurve::Filmic: { // Hable-ish, normalized
      auto h=[](double v){ return ((v*(0.15*v+0.10*0.50)+0.20*0.02)/(v*(0.15*v+0.50)+0.20*0.30))-0.02/0.30; };
      return clamp01(h(x*2)/h(11.2)); }
  } return x;
}
static double srgbEncode(double v){ v=clamp01(v);
  return v<=0.0031308?12.92*v:1.055*std::pow(v,1/2.4)-0.055; }
ColorRgb tonemap(ColorRgb hdr,const PostParams& p){
  ColorRgb e=applyExposure(hdr,p.exposureEv);
  // luminance-preserving curve application keeps hue better than per-channel
  double lum=luminance(e);
  ColorRgb mapped;
  if(lum>1e-9){ double m=tonemapScalar(lum,p.curve); mapped=e*(m/lum); }
  else mapped={tonemapScalar(e.r,p.curve),tonemapScalar(e.g,p.curve),tonemapScalar(e.b,p.curve)};
  double l2=luminance(mapped);
  mapped={lerp(l2,mapped.r,p.saturation),lerp(l2,mapped.g,p.saturation),lerp(l2,mapped.b,p.saturation)};
  auto finish=[&](double v){
    v=(v-0.5)*p.contrast+0.5; v=clamp01(v);
    return p.srgbEncode?srgbEncode(v):std::pow(v,1.0/std::max(0.1,p.gamma));
  };
  return {finish(mapped.r),finish(mapped.g),finish(mapped.b)};
}
double bloomWeight(double lum,const PostParams& p){
  double knee=std::max(1e-6,p.bloomKnee);
  return smoothstep(p.bloomThreshold-knee,p.bloomThreshold+knee,lum);
}
ColorRgb bloomContribution(ColorRgb hdr,const PostParams& p){
  ColorRgb e=applyExposure(hdr,p.exposureEv);
  return e*(bloomWeight(luminance(e),p)*std::max(0.0,p.bloomIntensity));
}
double autoExposureEv(double avg,double target,double mn,double mx){
  if(avg<=1e-9) return mx;
  return clampd(std::log2(target/avg),mn,mx);
}

// -------------------------------------------------------------------- haze
double hazeSigma(const HazeParams& h){ return clamp01(h.density01)*std::max(0.0,h.scatteringPerMetre); }
double hazeTransmittance(double d,const HazeParams& h){ return std::exp(-hazeSigma(h)*std::max(0.0,d)); }
double phaseHG(double cosTheta,double g){
  g=clampd(g,-0.95,0.95); double c=clampd(cosTheta,-1,1);
  double denom=std::pow(1+g*g-2*g*c,1.5);
  return (1-g*g)/(4*kPi*std::max(1e-9,denom));
}
double hazeBeamVisibility(Vec3 cam,Vec3 rayDir,double rayLen,Vec3 apex,Vec3 beamDir,
                          double halfAngleDeg,double intensity,const HazeParams& h,int steps){
  double sigma=hazeSigma(h); if(sigma<=0||intensity<=0||rayLen<=0) return 0;
  Vec3 rd=rayDir.normalized(), bd=beamDir.normalized();
  double cosHalf=std::cos(deg2rad(clampd(halfAngleDeg,0.1,89)));
  steps=std::clamp(steps,1,512);
  double sum=0, ds=rayLen/steps;
  for(int i=0;i<steps;++i){
    Vec3 p=cam+rd*((i+0.5)*ds);
    Vec3 fromApex=p-apex; double dist=fromApex.length(); if(dist<0.05) continue;
    Vec3 lightDir=fromApex*(1.0/dist);
    double cosCone=bd.dot(lightDir); if(cosCone<cosHalf) continue;
    double coneFall=lerp(0.15,1.0,smoothstep(cosHalf,1.0,cosCone));
    double beamI=intensity*coneFall/(dist*dist);
    double cosTheta=rd.dot(lightDir); // scattering angle vs view
    double tr=hazeTransmittance((i+0.5)*ds,h)*hazeTransmittance(dist,h);
    sum+=beamI*sigma*phaseHG(cosTheta,h.anisotropyG)*4*kPi*tr*ds;
  }
  return sum;
}
ColorRgb hazeFogBlend(ColorRgb scene,double distanceM,const HazeParams& h){
  double tr=hazeTransmittance(distanceM,h);
  return scene*tr+h.hazeColor*(1-tr);
}

// -------------------------------------------------------------- color wheel
ColorWheel ColorWheel::standard(){
  ColorWheel w; w.slots={
    {"Open",{1,1,1}},{"Red",{1,0.05,0.05}},{"Amber",{1,0.55,0.05}},
    {"Yellow",{1,0.9,0.1}},{"Green",{0.05,0.9,0.25}},{"Cyan",{0.05,0.85,0.95}},
    {"Blue",{0.1,0.2,1}},{"Magenta",{0.95,0.1,0.85}},{"UV-ish violet",{0.45,0.1,0.95}},
    {"CTO warm",{1,0.72,0.45}}};
  return w;
}
static double wrap01(double v){ v=std::fmod(v,1.0); return v<0?v+1:v; }
ColorRgb ColorWheel::colorAt(double pos) const {
  if(slots.empty()) return {1,1,1};
  double f=wrap01(pos)*slots.size();
  int i=(int)std::floor(f)%(int)slots.size(); int j=(i+1)%(int)slots.size();
  double t=f-std::floor(f);
  // hold colour near slot centres, blend only in the middle transition band
  double blend=smoothstep(0.35,0.65,t);
  ColorRgb a=slots[i].color,b=slots[j].color;
  return {lerp(a.r,b.r,blend),lerp(a.g,b.g,blend),lerp(a.b,b.b,blend)};
}
int ColorWheel::nearestSlot(double pos) const {
  if(slots.empty()) return -1;
  return (int)std::lround(wrap01(pos)*slots.size())%(int)slots.size();
}
double ColorWheel::snapPosition(double pos) const {
  if(slots.empty()) return 0;
  return (double)nearestSlot(pos)/slots.size();
}
double ColorWheel::advance(double pos,double rpm,double dt) const {
  if(slots.empty()) return wrap01(pos);
  return wrap01(pos + rpm/60.0*dt); // 1 rev = full wheel cycle
}

// -------------------------------------------------------------- multipixel
std::vector<PixelEmitter> pixelLayout(const PixelMapParams& p){
  std::vector<PixelEmitter> out; int idx=0;
  auto push=[&](Vec3 pos){ PixelEmitter e;e.index=idx;e.localPos=pos;
    e.dmxOffset=idx*std::max(1,p.channelsPerPixel); ++idx; out.push_back(e); };
  switch(p.layout){
    case PixelLayout::Bar: {
      int n=std::max(1,p.countX);
      for(int i=0;i<n;++i) push({(i-(n-1)/2.0)*p.pitchM,0,0}); break; }
    case PixelLayout::Grid: case PixelLayout::MatrixSerpentine: {
      int nx=std::max(1,p.countX), ny=std::max(1,p.countY);
      // DMX order: serpentine reverses odd rows; positions stay geometric.
      std::vector<PixelEmitter> cells;
      for(int y=0;y<ny;++y) for(int x=0;x<nx;++x){
        PixelEmitter e; e.localPos={(x-(nx-1)/2.0)*p.pitchM,((ny-1)/2.0-y)*p.pitchM,0};
        e.index=y*nx+x; cells.push_back(e); }
      if(p.layout==PixelLayout::MatrixSerpentine){
        std::vector<PixelEmitter> ordered;
        for(int y=0;y<ny;++y){ if(y%2==0) for(int x=0;x<nx;++x) ordered.push_back(cells[y*nx+x]);
                              else for(int x=nx-1;x>=0;--x) ordered.push_back(cells[y*nx+x]); }
        cells=ordered;
      }
      for(auto& e:cells){ e.dmxOffset=idx*std::max(1,p.channelsPerPixel); e.index=idx++; out.push_back(e); }
      break; }
    case PixelLayout::Ring: {
      int n=std::max(1,p.countX);
      for(int i=0;i<n;++i){ double a=2*kPi*i/n;
        push({std::cos(a)*p.radiusM,std::sin(a)*p.radiusM,0}); } break; }
  }
  return out;
}
static ColorRgb hsv(double h,double s,double v){
  h=wrap01(h)*6; int i=(int)std::floor(h)%6; double f=h-std::floor(h);
  double p=v*(1-s),q=v*(1-s*f),t=v*(1-s*(1-f));
  switch(i){case 0:return{v,t,p};case 1:return{q,v,p};case 2:return{p,v,t};
            case 3:return{p,q,v};case 4:return{t,p,v};default:return{v,p,q};}
}
std::vector<PixelEmitter> mapPixels(const PixelMapParams& p,PixelPattern pattern,
                                    ColorRgb a,ColorRgb b,double phase,double dimmer){
  auto px=pixelLayout(p);
  // normalized coords from local positions
  double minX=1e18,maxX=-1e18,minY=1e18,maxY=-1e18;
  for(auto& e:px){minX=std::min(minX,e.localPos.x);maxX=std::max(maxX,e.localPos.x);
                  minY=std::min(minY,e.localPos.y);maxY=std::max(maxY,e.localPos.y);}
  int n=(int)px.size();
  for(auto& e:px){
    double u=maxX>minX?(e.localPos.x-minX)/(maxX-minX):0.5;
    double v=maxY>minY?(e.localPos.y-minY)/(maxY-minY):0.5;
    double f=n<=1?0:(double)e.index/(n-1);
    ColorRgb c=a; double inten=1;
    switch(pattern){
      case PixelPattern::Solid: c=a; break;
      case PixelPattern::GradientX: c={lerp(a.r,b.r,u),lerp(a.g,b.g,u),lerp(a.b,b.b,u)}; break;
      case PixelPattern::GradientY: c={lerp(a.r,b.r,v),lerp(a.g,b.g,v),lerp(a.b,b.b,v)}; break;
      case PixelPattern::Chase: { double d=std::abs(wrap01(f-phase+0.5)-0.5);
        inten=std::max(0.0,1-d*6); c=a; break; }
      case PixelPattern::SineWave: inten=0.5+0.5*std::sin(2*kPi*(f*2-phase)); c=a; break;
      case PixelPattern::Rainbow: c=hsv(f+phase,1,1); break;
      case PixelPattern::Checker: {
        int cx=(int)std::round(u*std::max(1,p.countX-1)), cy=(int)std::round(v*std::max(1,p.countY-1));
        c=((cx+cy)%2)?b:a; break; }
    }
    e.intensity=clamp01(inten)*clamp01(dimmer);
    e.color=c*e.intensity;
  }
  return px;
}
double pixelPowerW(const std::vector<PixelEmitter>& px,double wFull){
  double s=0; for(auto& e:px) s+=std::max({e.color.r,e.color.g,e.color.b})*wFull; return s;
}
} // namespace lumen::stage2

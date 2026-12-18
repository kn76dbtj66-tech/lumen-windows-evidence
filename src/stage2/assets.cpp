// stage2 parametric assets — original procedural geometry, demo/visual only.
#include "lumen/stage2/assets.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace lumen::stage2 {
using modules::clampd; using modules::clamp01; using modules::deg2rad; using modules::kPi;
using modules::toLower; using modules::containsCi;
static Vec3 cross(Vec3 a,Vec3 b){return{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
static Vec3 rotY(Vec3 v,double deg){double c=std::cos(deg2rad(deg)),s=std::sin(deg2rad(deg));
  return {v.x*c+v.z*s,v.y,-v.x*s+v.z*c};}
static Vec3 rotX(Vec3 v,double deg){double c=std::cos(deg2rad(deg)),s=std::sin(deg2rad(deg));
  return {v.x,v.y*c-v.z*s,v.y*s+v.z*c};}

const char* toString(AssetKind k){
  switch(k){case AssetKind::Beam:return "beam";case AssetKind::Spot:return "spot";
  case AssetKind::Wash:return "wash";case AssetKind::Par:return "par";
  case AssetKind::Bar:return "bar";case AssetKind::Blinder:return "blinder";
  case AssetKind::Strobe:return "strobe";case AssetKind::Followspot:return "followspot";
  case AssetKind::Profile:return "profile";case AssetKind::Fresnel:return "fresnel";
  default:return "generic";}
}
std::optional<AssetKind> assetKindFromString(const std::string& s){
  std::string l=toLower(s);
  for(auto k:{AssetKind::Beam,AssetKind::Spot,AssetKind::Wash,AssetKind::Par,AssetKind::Bar,
              AssetKind::Blinder,AssetKind::Strobe,AssetKind::Followspot,AssetKind::Profile,
              AssetKind::Fresnel,AssetKind::Generic})
    if(l==toString(k)) return k;
  return std::nullopt;
}
void Mesh::recomputeBounds(){ bounds=Aabb{}; for(auto& p:positions) bounds.expand(p); }

// ------------------------------------------------------------- primitives
static MeshPart beginPart(Mesh& m,const std::string& name,Vec3 pivot,ColorRgb c,bool em){
  MeshPart part; part.name=name; part.indexStart=(std::uint32_t)m.indices.size();
  part.pivot=pivot; part.color=c; part.emissive=em; return part;
}
static MeshPart endPart(Mesh& m,MeshPart part){
  part.indexCount=(std::uint32_t)m.indices.size()-part.indexStart;
  m.pivots[part.name]=part.pivot; m.parts.push_back(part); return part;
}
static void tri(Mesh& m,std::uint32_t a,std::uint32_t b,std::uint32_t c){
  m.indices.push_back(a);m.indices.push_back(b);m.indices.push_back(c); }
static std::uint32_t vert(Mesh& m,Vec3 p,Vec3 n){
  m.positions.push_back(p); m.normals.push_back(n.normalized());
  return (std::uint32_t)m.positions.size()-1; }

MeshPart appendBox(Mesh& m,const std::string& name,Vec3 center,Vec3 size,ColorRgb color,
                   double rotYDeg,bool emissive){
  auto part=beginPart(m,name,center,color,emissive);
  Vec3 h{size.x/2,size.y/2,size.z/2};
  struct Face{Vec3 n; Vec3 c[4];};
  Face faces[6]={
    {{0,0,1},{{-h.x,-h.y,h.z},{h.x,-h.y,h.z},{h.x,h.y,h.z},{-h.x,h.y,h.z}}},
    {{0,0,-1},{{h.x,-h.y,-h.z},{-h.x,-h.y,-h.z},{-h.x,h.y,-h.z},{h.x,h.y,-h.z}}},
    {{1,0,0},{{h.x,-h.y,h.z},{h.x,-h.y,-h.z},{h.x,h.y,-h.z},{h.x,h.y,h.z}}},
    {{-1,0,0},{{-h.x,-h.y,-h.z},{-h.x,-h.y,h.z},{-h.x,h.y,h.z},{-h.x,h.y,-h.z}}},
    {{0,1,0},{{-h.x,h.y,h.z},{h.x,h.y,h.z},{h.x,h.y,-h.z},{-h.x,h.y,-h.z}}},
    {{0,-1,0},{{-h.x,-h.y,-h.z},{h.x,-h.y,-h.z},{h.x,-h.y,h.z},{-h.x,-h.y,h.z}}},
  };
  for(auto& f:faces){ std::uint32_t ids[4];
    for(int i=0;i<4;++i) ids[i]=vert(m,center+rotY(f.c[i],rotYDeg),rotY(f.n,rotYDeg));
    tri(m,ids[0],ids[1],ids[2]); tri(m,ids[0],ids[2],ids[3]); }
  return endPart(m,part);
}
static void basisFor(Vec3 axis,Vec3& u,Vec3& v){
  Vec3 a=axis.normalized();
  u=cross(a,{0,1,0}); if(u.length()<1e-6)u={1,0,0}; u=u.normalized(); v=cross(a,u);
}
MeshPart appendCylinder(Mesh& m,const std::string& name,Vec3 center,double radius,double height,
                        int segments,ColorRgb color,Vec3 axis,bool capped,bool emissive){
  auto part=beginPart(m,name,center,color,emissive);
  segments=std::clamp(segments,3,128);
  Vec3 a=axis.normalized(),u,v; basisFor(a,u,v);
  std::vector<std::uint32_t> bot,top;
  for(int i=0;i<segments;++i){ double t=2*kPi*i/segments;
    Vec3 n=u*std::cos(t)+v*std::sin(t);
    bot.push_back(vert(m,center-a*(height/2)+n*radius,n));
    top.push_back(vert(m,center+a*(height/2)+n*radius,n)); }
  for(int i=0;i<segments;++i){ int j=(i+1)%segments;
    tri(m,bot[i],bot[j],top[j]); tri(m,bot[i],top[j],top[i]); }
  if(capped) for(int side=0;side<2;++side){
    Vec3 n=a*(side?1.0:-1.0); Vec3 c=center+a*(side?height/2:-height/2);
    auto ci=vert(m,c,n); std::vector<std::uint32_t> ring;
    for(int i=0;i<segments;++i){ double t=2*kPi*i/segments;
      ring.push_back(vert(m,c+(u*std::cos(t)+v*std::sin(t))*radius,n)); }
    for(int i=0;i<segments;++i){ int j=(i+1)%segments;
      if(side) tri(m,ci,ring[i],ring[j]); else tri(m,ci,ring[j],ring[i]); }
  }
  return endPart(m,part);
}
MeshPart appendCone(Mesh& m,const std::string& name,Vec3 apex,Vec3 baseCenter,double baseRadius,
                    int segments,ColorRgb color,bool emissive){
  auto part=beginPart(m,name,baseCenter,color,emissive);
  segments=std::clamp(segments,3,128);
  Vec3 axis=(baseCenter-apex).normalized(),u,v; basisFor(axis,u,v);
  auto ai=vert(m,apex,axis*(-1));
  std::vector<std::uint32_t> ring;
  for(int i=0;i<segments;++i){ double t=2*kPi*i/segments;
    Vec3 n=u*std::cos(t)+v*std::sin(t);
    ring.push_back(vert(m,baseCenter+n*baseRadius,n)); }
  for(int i=0;i<segments;++i){ int j=(i+1)%segments; tri(m,ai,ring[j],ring[i]); }
  auto ci=vert(m,baseCenter,axis);
  for(int i=0;i<segments;++i){ int j=(i+1)%segments; tri(m,ci,ring[i],ring[j]); }
  return endPart(m,part);
}
MeshPart appendSphere(Mesh& m,const std::string& name,Vec3 center,double radius,
                      int widthSeg,int heightSeg,ColorRgb color,bool emissive){
  auto part=beginPart(m,name,center,color,emissive);
  widthSeg=std::clamp(widthSeg,4,64); heightSeg=std::clamp(heightSeg,3,48);
  std::vector<std::vector<std::uint32_t>> rows;
  for(int y=0;y<=heightSeg;++y){ double phi=kPi*y/heightSeg; std::vector<std::uint32_t> row;
    for(int x=0;x<=widthSeg;++x){ double th=2*kPi*x/widthSeg;
      Vec3 n{std::sin(phi)*std::cos(th),std::cos(phi),std::sin(phi)*std::sin(th)};
      row.push_back(vert(m,center+n*radius,n)); }
    rows.push_back(row); }
  for(int y=0;y<heightSeg;++y) for(int x=0;x<widthSeg;++x){
    tri(m,rows[y][x],rows[y+1][x],rows[y+1][x+1]);
    tri(m,rows[y][x],rows[y+1][x+1],rows[y][x+1]); }
  return endPart(m,part);
}
MeshPart appendDisc(Mesh& m,const std::string& name,Vec3 center,double radius,int segments,
                    ColorRgb color,Vec3 normal,bool emissive){
  auto part=beginPart(m,name,center,color,emissive);
  segments=std::clamp(segments,3,128);
  Vec3 n=normal.normalized(),u,v; basisFor(n,u,v);
  auto ci=vert(m,center,n); std::vector<std::uint32_t> ring;
  for(int i=0;i<segments;++i){ double t=2*kPi*i/segments;
    ring.push_back(vert(m,center+(u*std::cos(t)+v*std::sin(t))*radius,n)); }
  for(int i=0;i<segments;++i){ int j=(i+1)%segments; tri(m,ci,ring[i],ring[j]); }
  return endPart(m,part);
}

// ------------------------------------------------------------------ assets
AssetParams defaultAssetParams(AssetKind k){
  AssetParams p; p.kind=k;
  switch(k){
    case AssetKind::Beam: p.widthM=0.34;p.heightM=0.60;p.depthM=0.38;p.lensDiameterM=0.13;break;
    case AssetKind::Spot: p.widthM=0.38;p.heightM=0.66;p.depthM=0.42;p.lensDiameterM=0.17;break;
    case AssetKind::Wash: p.widthM=0.40;p.heightM=0.58;p.depthM=0.36;p.lensDiameterM=0.24;break;
    case AssetKind::Par: p.widthM=0.26;p.heightM=0.34;p.depthM=0.30;p.lensDiameterM=0.20;break;
    case AssetKind::Bar: p.widthM=1.0;p.heightM=0.18;p.depthM=0.14;p.lensDiameterM=0.07;p.pixelCount=10;break;
    case AssetKind::Blinder: p.widthM=0.44;p.heightM=0.44;p.depthM=0.22;p.lensDiameterM=0.15;p.pixelCount=4;break;
    case AssetKind::Strobe: p.widthM=0.42;p.heightM=0.24;p.depthM=0.16;p.lensDiameterM=0.30;p.pixelCount=1;break;
    case AssetKind::Followspot: p.widthM=0.34;p.heightM=1.35;p.depthM=0.95;p.lensDiameterM=0.20;break;
    case AssetKind::Profile: p.widthM=0.30;p.heightM=0.42;p.depthM=0.72;p.lensDiameterM=0.15;break;
    case AssetKind::Fresnel: p.widthM=0.34;p.heightM=0.44;p.depthM=0.40;p.lensDiameterM=0.22;break;
    case AssetKind::Generic: p.widthM=0.35;p.heightM=0.45;p.depthM=0.35;p.lensDiameterM=0.15;break;
  }
  return p;
}
static int segFor(Lod lod,int hi,int med,int lo){ return lod==Lod::High?hi:lod==Lod::Medium?med:lo; }

Mesh generateAsset(const AssetParams& pin,Lod lod){
  AssetParams p=pin;
  p.widthM=clampd(p.widthM,0.05,3); p.heightM=clampd(p.heightM,0.05,3);
  p.depthM=clampd(p.depthM,0.05,3); p.lensDiameterM=clampd(p.lensDiameterM,0.02,1.5);
  Mesh m; const ColorRgb body=p.bodyColor, dark{0.07,0.07,0.09}, metal{0.4,0.42,0.48};
  const int seg=segFor(lod,28,16,8), segS=segFor(lod,16,10,6);
  const bool detail=lod!=Lod::Low;
  double W=p.widthM,H=p.heightM,D=p.depthM, lensR=p.lensDiameterM/2;
  auto movingHead=[&](double headScale,double lensScale,bool dome){
    double baseH=H*0.16;
    appendBox(m,"base",{0,baseH/2,0},{W*0.82,baseH,D*0.8},body);
    if(detail) appendBox(m,"display",{0,baseH*0.55,D*0.41},{W*0.4,baseH*0.5,0.01},
                         {0.1,0.5,0.7},0,true);
    m.pivots["pan"]={0,baseH,0};
    double yokeTop=H*0.92, armT=W*0.09;
    for(double sx:{-1.,1.}) // yoke arms, posed by pan
      appendBox(m,sx<0?"yoke-left":"yoke-right",
                rotY({sx*(W/2-armT/2),(baseH+yokeTop)/2,0},p.panDeg),
                {armT,yokeTop-baseH,D*0.34},body,p.panDeg);
    appendCylinder(m,"yoke-cross",rotY({0,baseH+0.02,0},p.panDeg),armT*0.7,W*0.8,segS,metal,
                   rotY({1,0,0},p.panDeg));
    Vec3 tiltPivot={0,H*0.62,0};
    m.pivots["tilt"]=rotY(tiltPivot,p.panDeg);
    auto headPt=[&](Vec3 local){ // tilt about X at pivot, then pan about Y
      return rotY(tiltPivot+rotX(local-tiltPivot,p.tiltDeg),p.panDeg); };
    auto headDir=[&](Vec3 d){ return rotY(rotX(d,p.tiltDeg),p.panDeg); };
    double headH=H*0.52*headScale, headW=W*0.62*headScale;
    Vec3 headC=headPt({0,H*0.62,0});
    if(dome){ // wash: rounded head
      appendSphere(m,"head",headC,std::max(headW,headH)*0.52,seg,segS,body);
    } else {
      appendCylinder(m,"head",headC,headW/2,headH,seg,body,headDir({0,0,1}));
      appendCone(m,"head-rear",headPt({0,H*0.62,-headH*0.72}),headPt({0,H*0.62,-headH/2}),
                 headW*0.42,seg,body);
    }
    Vec3 lensC=headPt({0,H*0.62,headH/2+0.005});
    appendDisc(m,"lens",lensC,lensR*lensScale,seg,p.lensColor,headDir({0,0,1}),true);
    m.pivots["lens"]=lensC;
    if(detail) for(double sx:{-1.,1.})
      appendCylinder(m,"tilt-knob",rotY({sx*W/2,H*0.62,0},p.panDeg),0.035,0.03,segS,metal,
                     rotY({1,0,0},p.panDeg));
  };
  switch(p.kind){
    case AssetKind::Beam: movingHead(0.92,0.85,false); break;
    case AssetKind::Spot: movingHead(1.0,1.0,false); break;
    case AssetKind::Wash: movingHead(1.05,1.25,true); break;
    case AssetKind::Par: {
      appendCylinder(m,"can",{0,H*0.55,0},W/2,D,seg,body,{0,0,1},false);
      appendDisc(m,"lens",{0,H*0.55,D/2},lensR,seg,p.lensColor,{0,0,1},true);
      appendDisc(m,"rear",{0,H*0.55,-D/2},W*0.42,seg,dark,{0,0,-1});
      for(double sx:{-1.,1.}) appendBox(m,"yoke",{sx*(W/2+0.02),H*0.42,0},{0.03,H*0.8,0.05},metal);
      appendBox(m,"yoke-base",{0,0.03,0},{W+0.07,0.04,0.08},metal);
      if(detail) appendBox(m,"barn-door-top",{0,H*0.55+W/2+0.05,D/2+0.04},{W*0.9,0.14,0.01},dark);
      m.pivots["lens"]={0,H*0.55,D/2}; m.pivots["tilt"]={0,H*0.55,0};
      break; }
    case AssetKind::Bar: {
      appendBox(m,"body",{0,H/2,0},{W,H*0.72,D},body);
      int n=std::clamp(p.pixelCount,1,64);
      for(int i=0;i<n;++i){ double x=n==1?0:-W/2+W*(i+0.5)/n;
        appendCylinder(m,"cell",{x,H/2,D/2},std::min(lensR,W/n*0.42),0.03,segS,dark,{0,0,1});
        appendDisc(m,"lens",{x,H/2,D/2+0.017},std::min(lensR,W/n*0.42)*0.85,segS,
                   p.lensColor,{0,0,1},true); }
      for(double sx:{-1.,1.}) appendBox(m,"foot",{sx*W*0.38,0.02,0},{0.08,0.04,D*1.5},metal);
      m.pivots["lens"]={0,H/2,D/2};
      break; }
    case AssetKind::Blinder: {
      appendBox(m,"panel",{0,H/2,0},{W,H*0.88,D*0.7},body);
      int n=std::clamp(p.pixelCount,1,16);
      int cols=(int)std::ceil(std::sqrt(n)), rows=(int)std::ceil((double)n/cols);
      int placed=0;
      for(int r=0;r<rows&&placed<n;++r) for(int c=0;c<cols&&placed<n;++c,++placed){
        double x=cols==1?0:-W/2+W*(c+0.5)/cols;
        double y=H*0.94-H*0.88*(r+0.5)/rows;
        double rr=std::min({lensR,W/cols*0.42,H/rows*0.42});
        appendCone(m,"reflector",{x,y,D*0.1},{x,y,D*0.45},rr,segS,metal);
        appendDisc(m,"lens",{x,y,D*0.46},rr*0.9,segS,{1,0.85,0.6},{0,0,1},true);
      }
      appendBox(m,"yoke-base",{0,0.03,0},{W*0.7,0.04,0.08},metal);
      m.pivots["lens"]={0,H/2,D/2};
      break; }
    case AssetKind::Strobe: {
      appendBox(m,"body",{0,H/2,0},{W,H,D},body);
      appendBox(m,"reflector",{0,H/2,D/2+0.01},{W*0.86,H*0.72,0.02},metal);
      appendBox(m,"lens",{0,H/2,D/2+0.025},{W*0.78,H*0.6,0.012},p.lensColor,0,true);
      if(detail) for(int i=0;i<5;++i)
        appendBox(m,"fin",{-W/2+W*(i+0.5)/5,H+0.015,0},{0.015,0.03,D*0.8},dark);
      m.pivots["lens"]={0,H/2,D/2};
      break; }
    case AssetKind::Followspot: {
      double barrelY=H*0.78;
      appendCylinder(m,"barrel",{0,barrelY,0},W/2,D*0.82,seg,body,{0,0,1});
      appendCone(m,"nose",{0,barrelY,D*0.58},{0,barrelY,D*0.41},W*0.42,seg,body);
      appendDisc(m,"lens",{0,barrelY,D*0.585},lensR,seg,p.lensColor,{0,0,1},true);
      appendCylinder(m,"rear-cap",{0,barrelY,-D*0.45},W*0.4,0.08,segS,dark,{0,0,1});
      if(detail){ appendBox(m,"handle",{0,barrelY+W/2+0.05,-D*0.25},{0.04,0.04,D*0.3},metal);
                  appendBox(m,"sight",{0,barrelY+W/2+0.03,D*0.2},{0.02,0.06,0.02},metal); }
      appendCylinder(m,"stand-post",{0,barrelY/2,0},0.035,barrelY-W/2,segS,metal);
      for(int i=0;i<3;++i){ double a=2*kPi*i/3+0.5;
        Vec3 foot{std::cos(a)*W*0.85,0.02,std::sin(a)*W*0.85};
        Vec3 mid=foot*0.5+Vec3{0,barrelY*0.32,0};
        Vec3 dir=foot-Vec3{0,barrelY*0.64,0};
        appendCylinder(m,"tripod-leg",mid,0.02,dir.length(),segS,metal,dir); }
      m.pivots["lens"]={0,barrelY,D*0.585}; m.pivots["tilt"]={0,barrelY,0};
      break; }
    case AssetKind::Profile: {
      appendCylinder(m,"body",{0,H*0.55,-D*0.12},W/2,D*0.55,seg,body,{0,0,1});
      appendCone(m,"lens-tube",{0,H*0.55,D*0.42},{0,H*0.55,D*0.16},lensR*1.15,seg,body);
      appendDisc(m,"lens",{0,H*0.55,D*0.425},lensR,seg,p.lensColor,{0,0,1},true);
      appendBox(m,"gate",{0,H*0.55,D*0.05},{W*0.8,H*0.5,0.06},dark);
      for(double sx:{-1.,1.}) appendBox(m,"yoke",{sx*(W/2+0.02),H*0.4,0},{0.03,H*0.75,0.05},metal);
      appendBox(m,"yoke-base",{0,0.03,0},{W+0.07,0.04,0.08},metal);
      if(detail) for(int i=0;i<4;++i){ double a=kPi/4+i*kPi/2;
        appendBox(m,"shutter-handle",{std::cos(a)*W*0.62,H*0.55+std::sin(a)*H*0.32,D*0.05},
                  {0.1,0.02,0.02},metal,0); }
      m.pivots["lens"]={0,H*0.55,D*0.425};
      break; }
    case AssetKind::Fresnel: {
      appendCylinder(m,"body",{0,H*0.55,0},W/2,D,seg,body,{0,0,1},false);
      // stepped fresnel rings
      int rings=detail?4:2;
      for(int i=0;i<rings;++i)
        appendCylinder(m,"fresnel-ring",{0,H*0.55,D/2+0.004*i},lensR*(1-0.16*i),0.008,seg,
                       p.lensColor,{0,0,1},true,true);
      appendDisc(m,"rear",{0,H*0.55,-D/2},W*0.42,seg,dark,{0,0,-1});
      for(double sx:{-1.,1.}) appendBox(m,"yoke",{sx*(W/2+0.02),H*0.42,0},{0.03,H*0.8,0.05},metal);
      appendBox(m,"yoke-base",{0,0.03,0},{W+0.07,0.04,0.08},metal);
      if(detail){ appendBox(m,"barn-door-top",{0,H*0.55+W/2+0.06,D/2+0.05},{W*0.95,0.16,0.01},dark);
                  appendBox(m,"barn-door-side",{W/2+0.06,H*0.55,D/2+0.05},{0.16,H*0.7,0.01},dark); }
      m.pivots["lens"]={0,H*0.55,D/2};
      break; }
    case AssetKind::Generic: {
      appendBox(m,"body",{0,H/2,0},{W,H,D},body);
      appendDisc(m,"lens",{0,H*0.6,D/2+0.005},lensR,seg,p.lensColor,{0,0,1},true);
      m.pivots["lens"]={0,H*0.6,D/2};
      break; }
  }
  m.pivots["base"]={0,0,0};
  m.pivots["hang"]={0,H,0};
  m.recomputeBounds();
  return m;
}
std::vector<AssetCatalogEntry> assetCatalog(){
  std::vector<AssetCatalogEntry> out;
  for(auto k:{AssetKind::Beam,AssetKind::Spot,AssetKind::Wash,AssetKind::Par,AssetKind::Bar,
              AssetKind::Blinder,AssetKind::Strobe,AssetKind::Followspot,AssetKind::Profile,
              AssetKind::Fresnel,AssetKind::Generic}){
    auto p=defaultAssetParams(k);
    auto hi=generateAsset(p,Lod::High), lo=generateAsset(p,Lod::Low);
    out.push_back({k,toString(k),p,hi.triangleCount(),lo.triangleCount(),
                   {p.widthM,p.heightM,p.depthM}});
  }
  return out;
}

// ------------------------------------------------------------------ export
std::string base64Encode(const std::vector<std::uint8_t>& data){
  static const char* T="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  for(size_t i=0;i<data.size();i+=3){
    std::uint32_t v=data[i]<<16;
    if(i+1<data.size())v|=data[i+1]<<8;
    if(i+2<data.size())v|=data[i+2];
    out+=T[(v>>18)&63]; out+=T[(v>>12)&63];
    out+=i+1<data.size()?T[(v>>6)&63]:'=';
    out+=i+2<data.size()?T[v&63]:'=';
  }
  return out;
}
static std::string fnum(double v){ char b[64]; std::snprintf(b,sizeof b,"%.6g",v); return b; }
std::string exportObj(const Mesh& m,const std::string& objectName){
  std::string s="# LUMEN parametric asset (original procedural geometry)\no "+objectName+"\n";
  for(auto& p:m.positions) s+="v "+fnum(p.x)+" "+fnum(p.y)+" "+fnum(p.z)+"\n";
  for(auto& n:m.normals) s+="vn "+fnum(n.x)+" "+fnum(n.y)+" "+fnum(n.z)+"\n";
  for(auto& part:m.parts){
    s+="g "+part.name+"\n";
    for(std::uint32_t i=part.indexStart;i+2<part.indexStart+part.indexCount;i+=3){
      s+="f";
      for(int k=0;k<3;++k){ auto idx=m.indices[i+k]+1;
        s+=" "+std::to_string(idx)+"//"+std::to_string(idx); }
      s+="\n";
    }
  }
  return s;
}
std::string exportGltfJson(const Mesh& m,const std::string& objectName){
  std::vector<std::uint8_t> buf;
  auto putFloat=[&](float f){ std::uint8_t b[4]; std::memcpy(b,&f,4); buf.insert(buf.end(),b,b+4); };
  auto putU32=[&](std::uint32_t v){ std::uint8_t b[4]; std::memcpy(b,&v,4); buf.insert(buf.end(),b,b+4); };
  size_t posOff=0;
  for(auto& p:m.positions){ putFloat((float)p.x);putFloat((float)p.y);putFloat((float)p.z); }
  size_t normOff=buf.size();
  for(auto& n:m.normals){ putFloat((float)n.x);putFloat((float)n.y);putFloat((float)n.z); }
  size_t idxOff=buf.size();
  for(auto i:m.indices) putU32(i);
  std::string s="{\"asset\":{\"version\":\"2.0\",\"generator\":\"LUMEN stage2 parametric\"},";
  s+="\"scene\":0,\"scenes\":[{\"name\":\""+objectName+"\",\"nodes\":[0]}],";
  // nodes: root + one per part (geometry already in asset space; pivot in extras)
  s+="\"nodes\":[{\"name\":\""+objectName+"\",\"children\":[";
  for(size_t i=0;i<m.parts.size();++i){ if(i)s+=","; s+=std::to_string(i+1); }
  s+="]}";
  for(size_t i=0;i<m.parts.size();++i){ auto& part=m.parts[i];
    s+=",{\"name\":\""+part.name+"\",\"mesh\":"+std::to_string(i)+
       ",\"extras\":{\"pivot\":["+fnum(part.pivot.x)+","+fnum(part.pivot.y)+","+fnum(part.pivot.z)+
       "],\"emissive\":"+(part.emissive?"true":"false")+"}}"; }
  s+="],\"meshes\":[";
  for(size_t i=0;i<m.parts.size();++i){ auto& part=m.parts[i]; if(i)s+=",";
    s+="{\"name\":\""+part.name+"\",\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1},"
       "\"indices\":"+std::to_string(2+i)+",\"material\":"+std::to_string(i)+",\"mode\":4}]}"; }
  s+="],\"materials\":[";
  for(size_t i=0;i<m.parts.size();++i){ auto& part=m.parts[i]; if(i)s+=",";
    s+="{\"name\":\""+part.name+"\",\"pbrMetallicRoughness\":{\"baseColorFactor\":["+
       fnum(clamp01(part.color.r))+","+fnum(clamp01(part.color.g))+","+fnum(clamp01(part.color.b))+
       ",1],\"metallicFactor\":0.1,\"roughnessFactor\":0.7}";
    if(part.emissive) s+=",\"emissiveFactor\":["+fnum(clamp01(part.color.r))+","+
                         fnum(clamp01(part.color.g))+","+fnum(clamp01(part.color.b))+"]";
    s+="}"; }
  s+="],\"buffers\":[{\"byteLength\":"+std::to_string(buf.size())+
     ",\"uri\":\"data:application/octet-stream;base64,"+base64Encode(buf)+"\"}],";
  s+="\"bufferViews\":["
     "{\"buffer\":0,\"byteOffset\":"+std::to_string(posOff)+",\"byteLength\":"+std::to_string(normOff-posOff)+",\"target\":34962},"
     "{\"buffer\":0,\"byteOffset\":"+std::to_string(normOff)+",\"byteLength\":"+std::to_string(idxOff-normOff)+",\"target\":34962},"
     "{\"buffer\":0,\"byteOffset\":"+std::to_string(idxOff)+",\"byteLength\":"+std::to_string(buf.size()-idxOff)+",\"target\":34963}],";
  s+="\"accessors\":[";
  Vec3 mn=m.bounds.valid?m.bounds.min:Vec3{}, mx=m.bounds.valid?m.bounds.max:Vec3{};
  s+="{\"bufferView\":0,\"componentType\":5126,\"count\":"+std::to_string(m.positions.size())+
     ",\"type\":\"VEC3\",\"min\":["+fnum(mn.x)+","+fnum(mn.y)+","+fnum(mn.z)+
     "],\"max\":["+fnum(mx.x)+","+fnum(mx.y)+","+fnum(mx.z)+"]},";
  s+="{\"bufferView\":1,\"componentType\":5126,\"count\":"+std::to_string(m.normals.size())+",\"type\":\"VEC3\"}";
  for(auto& part:m.parts)
    s+=",{\"bufferView\":2,\"byteOffset\":"+std::to_string(part.indexStart*4)+
       ",\"componentType\":5125,\"count\":"+std::to_string(part.indexCount)+",\"type\":\"SCALAR\"}";
  s+="],\"extras\":{\"pivots\":{";
  bool first=true;
  for(auto& [name,p]:m.pivots){ if(!first)s+=","; first=false;
    s+="\""+name+"\":["+fnum(p.x)+","+fnum(p.y)+","+fnum(p.z)+"]"; }
  s+="},\"boundsMin\":["+fnum(mn.x)+","+fnum(mn.y)+","+fnum(mn.z)+
     "],\"boundsMax\":["+fnum(mx.x)+","+fnum(mx.y)+","+fnum(mx.z)+"]}}";
  return s;
}

// ---------------------------------------------------------- smart matching
AssetKind classifyAssetText(const std::string& text,int pixelCount,double beamAngleDeg){
  std::string l=toLower(text);
  auto has=[&](const char* w){ return containsCi(l,w); };
  if(has("followspot")||has("follow spot")) return AssetKind::Followspot;
  if(has("blinder")) return AssetKind::Blinder;
  if(has("strobe")) return AssetKind::Strobe;
  if(has("bar")||has("batten")||has("strip")) return AssetKind::Bar;
  if(has("fresnel")) return AssetKind::Fresnel;
  if(has("profile")||has("ellipsoidal")||has("leko")) return AssetKind::Profile;
  if(has("par")) return AssetKind::Par;
  bool moving=has("moving")||has("head")||has("scanner");
  if(has("beam")) return AssetKind::Beam;
  if(has("wash")) return AssetKind::Wash;
  if(has("spot")) return AssetKind::Spot;
  if(pixelCount>=6) return AssetKind::Bar;
  if(pixelCount>=2&&pixelCount<=4) return AssetKind::Blinder;
  if(moving&&beamAngleDeg>0) return beamAngleDeg<6?AssetKind::Beam
                                   :beamAngleDeg>25?AssetKind::Wash:AssetKind::Spot;
  if(moving) return AssetKind::Spot;
  return AssetKind::Generic;
}
AssetKind classifyAsset(const fixtures::FixtureDefinition& def){
  std::string text=def.manufacturer+" "+def.model+" "+def.shortName;
  for(auto& c:def.categories) text+=" "+c;
  int pixels=def.matrix?def.matrix->pixelTotal():(int)def.emitters.size();
  double beam=def.optics.beamAngleMinDeg?*def.optics.beamAngleMinDeg:0;
  return classifyAssetText(text,pixels,beam);
}
AssetParams assetParamsFor(const fixtures::FixtureDefinition& def){
  AssetKind kind=classifyAsset(def);
  AssetParams p=defaultAssetParams(kind);
  if(def.physical.dimensionsMm){
    auto& d=*def.physical.dimensionsMm;
    // OFL order: width, height, depth (mm). Accept sane ranges only.
    if(d[0]>50&&d[0]<3000) p.widthM=d[0]/1000.0;
    if(d[1]>50&&d[1]<3000) p.heightM=d[1]/1000.0;
    if(d[2]>50&&d[2]<3000) p.depthM=d[2]/1000.0;
  }
  int pixels=def.matrix?def.matrix->pixelTotal():(int)def.emitters.size();
  if(pixels>0) p.pixelCount=std::clamp(pixels,1,64);
  if(kind==AssetKind::Beam) p.lensDiameterM=std::min(p.widthM*0.45,0.16);
  else if(kind==AssetKind::Wash) p.lensDiameterM=std::min(p.widthM*0.7,0.30);
  else p.lensDiameterM=clampd(p.widthM*0.5,0.05,0.35);
  return p;
}
MatchedAsset assetForMatch(const fixtures::MatchResult& match,Lod lod){
  MatchedAsset out;
  // Local mirror of fixtures::toString(MatchKind) to avoid a link dependency
  // on the matching TU for asset-only consumers.
  switch(match.kind){
    case fixtures::MatchKind::Exact: out.matchKind="Exact"; break;
    case fixtures::MatchKind::Equivalent: out.matchKind="Equivalent"; break;
    case fixtures::MatchKind::Similar: out.matchKind="Similar"; break;
    case fixtures::MatchKind::Parametric: out.matchKind="Parametric"; break;
    case fixtures::MatchKind::GenericFallback: out.matchKind="GenericFallback"; break;
    case fixtures::MatchKind::None: out.matchKind="None"; break;
  }
  out.isApproximate=match.isApproximate;
  out.approximation=match.approximation;
  if(const auto* def=match.definition()){
    out.params=assetParamsFor(*def);
    out.sourceName=def->manufacturer+" "+def->model;
  } else {
    out.params=defaultAssetParams(AssetKind::Generic);
    out.sourceName="(no match - generic placeholder)";
    out.isApproximate=true;
    if(out.approximation.empty()) out.approximation="no fixture matched; generic placeholder asset";
  }
  out.mesh=generateAsset(out.params,lod);
  return out;
}
} // namespace lumen::stage2

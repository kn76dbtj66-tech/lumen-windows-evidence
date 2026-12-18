// stage2 stage construction — see stage.hpp. Visual/demo only.
#include "lumen/stage2/stage.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

namespace lumen::stage2 {
using modules::clampd; using modules::clamp01; using modules::deg2rad;
using modules::kPi; using modules::lerp; using modules::rad2deg;
using modules::rotateEulerXyz; using modules::transformPoint; using modules::composeTransform;
using modules::toLower; using modules::containsCi;

double Vec2::length() const { return std::sqrt(x*x + y*y); }
static Vec3 cross(Vec3 a, Vec3 b){ return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x}; }

// ------------------------------------------------------------------- truss
TrussSegment generateBoxTruss(const BoxTrussParams& p, const Transform& t) {
  TrussSegment s; s.params = p; s.transform = t;
  const double L = std::max(0.05, p.lengthM);
  const double hw = std::max(0.05, p.sectionWM)/2, hh = std::max(0.05, p.sectionHM)/2;
  const int bays = std::max(1, (int)std::lround(L / std::max(0.1, p.bayLengthM)));
  s.bayCount = bays;
  auto X = [&](Vec3 local){ return transformPoint(t, local); };
  // chord corner offsets (y,z)
  const double cy[4] = {-hh, hh, hh, -hh}, cz[4] = {-hw, -hw, hw, hw};
  for (int c = 0; c < 4; ++c)
    s.members.push_back({TrussMemberKind::Chord, X({0,cy[c],cz[c]}), X({L,cy[c],cz[c]}), p.chordDiaM/2});
  const double bay = L / bays;
  for (int i = 0; i < bays; ++i) {
    double x0 = i*bay, x1 = (i+1)*bay;
    for (int f = 0; f < 4; ++f) { // face f between chord f and f+1
      int a = f, b = (f+1)%4;
      // alternating diagonal direction per bay for a woven look
      Vec3 p0 = (i%2==0) ? Vec3{x0,cy[a],cz[a]} : Vec3{x0,cy[b],cz[b]};
      Vec3 p1 = (i%2==0) ? Vec3{x1,cy[b],cz[b]} : Vec3{x1,cy[a],cz[a]};
      s.members.push_back({TrussMemberKind::Brace, X(p0), X(p1), p.braceDiaM/2});
      // vertical rung at bay start
      s.members.push_back({TrussMemberKind::Brace, X({x0,cy[a],cz[a]}), X({x0,cy[b],cz[b]}), p.braceDiaM/2});
    }
  }
  if (p.endFrames) for (double x : {0.0, L})
    for (int f = 0; f < 4; ++f) { int a=f,b=(f+1)%4;
      s.members.push_back({TrussMemberKind::EndFrame, X({x,cy[a],cz[a]}), X({x,cy[b],cz[b]}), p.braceDiaM/2}); }
  if (p.connectors) for (double x : {-0.04, L}) for (int c = 0; c < 4; ++c)
    s.members.push_back({TrussMemberKind::Connector, X({x,cy[c],cz[c]}), X({x+0.04,cy[c],cz[c]}), p.chordDiaM*0.35});
  for (auto& m : s.members) { s.tubeLengthM += m.lengthM(); s.bounds.expand(m.from); s.bounds.expand(m.to); }
  s.nominalMassKg = L * p.massPerMetreKg;
  return s;
}
StockSplit splitIntoStock(double totalM, std::vector<double> stockM) {
  StockSplit r; if (totalM <= 0) return r;
  std::sort(stockM.begin(), stockM.end(), std::greater<>());
  double rem = totalM;
  for (double st : stockM) { if (st <= 0) continue;
    while (rem >= st - 1e-9) { r.piecesM.push_back(st); rem -= st; } }
  r.remainderM = std::max(0.0, rem); return r;
}
TrussCorner generateCorner(CornerKind k, const BoxTrussParams& sec, double stubLengthM, const Transform& t) {
  TrussCorner c; c.kind = k;
  switch (k) {
    case CornerKind::TwoWay90: c.stubDirections = {{1,0,0},{0,0,1}}; break;
    case CornerKind::TwoWayStraight: c.stubDirections = {{1,0,0},{-1,0,0}}; break;
    case CornerKind::ThreeWayT: c.stubDirections = {{1,0,0},{-1,0,0},{0,0,1}}; break;
    case CornerKind::FourWayCross: c.stubDirections = {{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}}; break;
    case CornerKind::SixWayCube: c.stubDirections = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}; break;
  }
  // central cube node approximated by its 12 edges
  double hw = sec.sectionWM/2, hh = sec.sectionHM/2;
  auto X = [&](Vec3 v){ return transformPoint(t, v); };
  Vec3 corners[8]; int i=0;
  for (double sx:{-1.,1.}) for (double sy:{-1.,1.}) for (double sz:{-1.,1.}) corners[i++]={sx*hw,sy*hh,sz*hw};
  for (int a=0;a<8;++a) for (int b=a+1;b<8;++b) {
    Vec3 d = corners[a]-corners[b]; int diff = (std::abs(d.x)>1e-9)+(std::abs(d.y)>1e-9)+(std::abs(d.z)>1e-9);
    if (diff==1) c.members.push_back({TrussMemberKind::EndFrame, X(corners[a]), X(corners[b]), sec.braceDiaM/2});
  }
  for (Vec3 dir : c.stubDirections) {
    Vec3 start = dir * hw, end = dir * (hw + stubLengthM);
    // 4 stub chords offset perpendicular to dir
    Vec3 u = std::abs(dir.y) > 0.9 ? Vec3{1,0,0} : Vec3{0,1,0};
    Vec3 p1 = cross(dir,u).normalized(), p2 = cross(dir,p1).normalized();
    for (double a:{-1.,1.}) for (double b:{-1.,1.}) {
      Vec3 off = p1*(a*hw) + p2*(b*hh);
      c.members.push_back({TrussMemberKind::CornerStub, X(start+off), X(end+off), sec.chordDiaM/2});
    }
    c.members.push_back({TrussMemberKind::CornerStub, X(start), X(end), sec.braceDiaM/2});
  }
  for (auto& m : c.members) { c.bounds.expand(m.from); c.bounds.expand(m.to); }
  return c;
}
LoadAnnotation annotateLoad(Vec3 pos, double massKg, std::string label, double warnKg, double maxKg) {
  LoadAnnotation a; a.position = pos; a.massKg = std::max(0.0, massKg); a.label = std::move(label);
  a.severity01 = clamp01(a.massKg / std::max(1.0, maxKg));
  if (a.massKg <= warnKg) a.color = {0.2,0.9,0.4};
  else if (a.massKg <= maxKg) a.color = {1.0,0.75,0.15};
  else a.color = {1.0,0.25,0.2};
  return a;
}
TrussRun generateTrussRun(const std::vector<Vec3>& wp, const BoxTrussParams& p) {
  TrussRun r; if (wp.size() < 2) return r;
  for (size_t i = 0; i + 1 < wp.size(); ++i) {
    Vec3 d = wp[i+1] - wp[i]; double len = d.length(); if (len < 1e-6) continue;
    // yaw/pitch to aim +X along d (Euler XYZ: apply X then Y then Z; use yaw about Y + pitch about Z)
    double yaw = rad2deg(std::atan2(-d.z, d.x));
    double pitch = rad2deg(std::asin(clampd(d.y/len, -1, 1)));
    BoxTrussParams sp = p; sp.lengthM = len;
    Transform t; t.position = wp[i]; t.rotationDeg = {0, yaw, pitch};
    auto seg = generateBoxTruss(sp, t);
    r.bounds.expand(seg.bounds); r.totalLengthM += len; r.nominalMassKg += seg.nominalMassKg;
    r.segments.push_back(std::move(seg));
  }
  for (size_t i = 1; i + 1 < wp.size(); ++i) {
    Transform t; t.position = wp[i];
    auto c = generateCorner(CornerKind::TwoWay90, p, 0.25, t);
    r.bounds.expand(c.bounds); r.corners.push_back(std::move(c));
  }
  return r;
}

// ---------------------------------------------------------------- elements
const char* toString(ElementKind k) {
  switch (k) { case ElementKind::Pedana: return "pedana"; case ElementKind::Scala: return "scala";
    case ElementKind::Rampa: return "rampa"; case ElementKind::Quinta: return "quinta";
    case ElementKind::Fondale: return "fondale"; default: return "generic"; }
}
std::optional<ElementKind> elementKindFromString(const std::string& s) {
  std::string l = toLower(s);
  if (containsCi(l,"pedana")||containsCi(l,"riser")||containsCi(l,"platform")||containsCi(l,"palco")) return ElementKind::Pedana;
  if (containsCi(l,"scala")||containsCi(l,"stair")||containsCi(l,"gradin")) return ElementKind::Scala;
  if (containsCi(l,"rampa")||containsCi(l,"ramp")) return ElementKind::Rampa;
  if (containsCi(l,"quinta")||containsCi(l,"wing")||containsCi(l,"flat")) return ElementKind::Quinta;
  if (containsCi(l,"fondale")||containsCi(l,"backdrop")||containsCi(l,"curtain")||containsCi(l,"sipario")) return ElementKind::Fondale;
  if (containsCi(l,"generic")||containsCi(l,"box")) return ElementKind::GenericBox;
  return std::nullopt;
}
StageElement generateElement(ElementKind k, const ElementParams& pin, const Transform& t) {
  StageElement e; e.kind = k; e.params = pin; e.transform = t;
  ElementParams p = pin;
  p.widthM = std::max(0.1,p.widthM); p.depthM = std::max(0.1,p.depthM);
  p.heightM = std::max(0.05,p.heightM); p.thicknessM = clampd(p.thicknessM,0.01,0.3);
  e.footprintAreaM2 = p.widthM * p.depthM;
  auto add = [&](std::string name, Vec3 c, Vec3 sz, ColorRgb col, double yaw=0){
    BoxPart b; b.name=std::move(name); b.center=transformPoint(t,c);
    b.sizeM={sz.x*t.scale.x, sz.y*t.scale.y, sz.z*t.scale.z};
    b.rotationYDeg = yaw + t.rotationDeg.y; b.color = col; e.parts.push_back(b);
    // bounds from 8 rotated corners (yaw only, exact for our parts)
    double cy=std::cos(deg2rad(b.rotationYDeg)), sy=std::sin(deg2rad(b.rotationYDeg));
    for (double sx:{-1.,1.}) for (double syy:{-1.,1.}) for (double sz:{-1.,1.}) {
      Vec3 l{sx*b.sizeM.x/2, syy*b.sizeM.y/2, sz*b.sizeM.z/2};
      e.bounds.expand(b.center + Vec3{l.x*cy + l.z*sy, l.y, -l.x*sy + l.z*cy});
    } };
  const ColorRgb deck{0.16,0.17,0.22}, frame{0.45,0.47,0.55}, cloth{0.10,0.10,0.16};
  switch (k) {
    case ElementKind::Pedana: {
      e.topHeightM = p.heightM;
      add("deck", {0,p.heightM-p.thicknessM/2,0}, {p.widthM,p.thicknessM,p.depthM}, deck);
      int legs = std::max(4, p.legs);
      int perSide = std::max(2, (legs+1)/2);
      for (int i=0;i<perSide;++i) for (double sz:{-1.,1.}) {
        double x = perSide==1?0:lerp(-p.widthM/2+0.08, p.widthM/2-0.08, (double)i/(perSide-1));
        add("leg", {x,(p.heightM-p.thicknessM)/2, sz*(p.depthM/2-0.08)},
            {0.05, std::max(0.02,p.heightM-p.thicknessM), 0.05}, frame);
      }
      add("skirt-front", {0,p.heightM/2,p.depthM/2-0.01}, {p.widthM,p.heightM,0.02}, cloth);
      break; }
    case ElementKind::Scala: {
      e.topHeightM = p.heightM;
      int steps = std::max(1, (int)std::ceil(p.heightM / 0.19)); // riser <= 19 cm
      e.stepCount = steps; e.riserM = p.heightM/steps;
      e.treadM = std::max(0.20, p.depthM/steps);
      for (int i=0;i<steps;++i) {
        double topY = e.riserM*(i+1);
        double z = -p.depthM/2 + e.treadM*(i+0.5); // climbs toward -z (upstage)
        add("step", {0, topY/2, z}, {p.widthM, topY, e.treadM}, deck);
      }
      for (double sx:{-1.,1.}) // stringer hint
        add("stringer", {sx*(p.widthM/2-0.025), p.heightM/2, 0}, {0.05,p.heightM,p.depthM}, frame);
      break; }
    case ElementKind::Rampa: {
      e.topHeightM = p.heightM;
      e.slopeLengthM = std::hypot(p.depthM, p.heightM);
      e.slopeDeg = rad2deg(std::atan2(p.heightM, p.depthM));
      // sloped deck as N flat slats approximating the incline (exact endpoints)
      int slats = std::max(4, (int)std::ceil(p.depthM/0.25));
      for (int i=0;i<slats;++i) {
        double f0=(double)i/slats, f1=(double)(i+1)/slats, fm=(f0+f1)/2;
        double z = lerp(p.depthM/2, -p.depthM/2, fm);
        double y = lerp(0.0, p.heightM, fm);
        add("slat", {0, y-p.thicknessM/2, z}, {p.widthM, p.thicknessM, p.depthM/slats+0.01}, deck);
      }
      for (double sx:{-1.,1.})
        add("side", {sx*(p.widthM/2-0.02), p.heightM/4, 0}, {0.04, p.heightM/2, p.depthM}, frame);
      break; }
    case ElementKind::Quinta: {
      add("panel", {0,p.heightM/2,0}, {p.widthM,p.heightM,p.thicknessM}, cloth);
      if (p.framed) {
        for (double sx:{-1.,1.}) add("frame-v",{sx*(p.widthM/2-0.03),p.heightM/2,-p.thicknessM},
                                     {0.06,p.heightM,0.04}, frame);
        add("frame-top",{0,p.heightM-0.03,-p.thicknessM},{p.widthM,0.06,0.04},frame);
        add("frame-bottom",{0,0.03,-p.thicknessM},{p.widthM,0.06,0.04},frame);
        for (double sx:{-1.,1.}) add("foot",{sx*(p.widthM/2-0.15),0.03,-0.25},{0.06,0.06,0.6},frame);
      }
      break; }
    case ElementKind::Fondale: {
      int pleats = std::clamp(p.pleats, 1, 64);
      double pw = p.widthM/pleats;
      for (int i=0;i<pleats;++i) {
        double x = -p.widthM/2 + pw*(i+0.5);
        double z = 0.06*std::sin(i*kPi); // alternating fold depth
        add("pleat", {x,p.heightM/2,z}, {pw*0.98,p.heightM,p.thicknessM}, cloth,
            (i%2? 18.0 : -18.0));
      }
      if (p.framed) add("header",{0,p.heightM+0.04,0},{p.widthM,0.08,0.08},frame);
      break; }
    case ElementKind::GenericBox:
      e.topHeightM = p.heightM;
      add("box", {0,p.heightM/2,0}, {p.widthM,p.heightM,p.depthM}, deck);
      break;
  }
  return e;
}
std::vector<ElementCatalogEntry> elementCatalog() {
  using K = ElementKind;
  return {
    {K::Pedana,"Pedana","Platform / riser",{2,1,0.4},"Modular deck with legs and skirt"},
    {K::Scala,"Scala","Stairs",{1.2,1.4,0.8},"Steps, riser <= 19 cm, climbs upstage"},
    {K::Rampa,"Rampa","Ramp",{1.2,3.0,0.6},"Inclined access deck with side cheeks"},
    {K::Quinta,"Quinta","Wing / flat",{1.5,0.1,3.0},"Framed vertical flat with feet"},
    {K::Fondale,"Fondale","Backdrop / curtain",{8,0.2,4.5},"Pleated backdrop with header"},
    {K::GenericBox,"Blocco","Generic box",{1,1,1},"Plain block (speaker stack, case...)"},
  };
}
std::optional<ElementCatalogEntry> findElement(const std::string& q) {
  for (auto& e : elementCatalog())
    if (containsCi(e.nameIt,q) || containsCi(e.nameEn,q) || containsCi(toString(e.kind),q)) return e;
  if (auto k = elementKindFromString(q))
    for (auto& e : elementCatalog()) if (e.kind==*k) return e;
  return std::nullopt;
}

// ------------------------------------------------------------------ prefab
PrefabInstance instantiatePrefab(const Prefab& pf, const Transform& at, bool mirrorX) {
  PrefabInstance inst; inst.prefabName = pf.name;
  for (auto item : pf.items) {
    if (mirrorX) { item.local.position.x = -item.local.position.x;
                   item.local.rotationDeg.y = -item.local.rotationDeg.y; }
    PlacedPrefabItem placed; placed.name = item.name; placed.kind = item.kind;
    placed.isTruss = item.isTruss;
    placed.world = composeTransform(at, item.local);
    if (item.isTruss) { placed.truss = generateBoxTruss(item.truss, placed.world);
                        inst.bounds.expand(placed.truss->bounds); }
    else { placed.element = generateElement(item.kind, item.params, placed.world);
           inst.bounds.expand(placed.element->bounds); }
    inst.items.push_back(std::move(placed));
  }
  return inst;
}
std::vector<Prefab> builtinPrefabs() {
  std::vector<Prefab> out;
  { Prefab pf{"Drum riser","Pedana 3x2 h0.4 + scala laterale",{}};
    pf.items.push_back({ElementKind::Pedana,"deck",{{0,0,0},{0,0,0},{1,1,1}},{3,2,0.4}});
    pf.items.push_back({ElementKind::Scala,"stairs",{{2.1,0,0},{0,-90,0},{1,1,1}},{1.2,1.2,0.4}});
    out.push_back(pf); }
  { Prefab pf{"Truss goalpost","Two uprights + top span (visual only)",{}};
    BoxTrussParams up; up.lengthM=4; BoxTrussParams top; top.lengthM=8;
    PrefabItem a; a.name="upright-l"; a.isTruss=true; a.truss=up;
    a.local={{-4,0,0},{0,0,90},{1,1,1}};
    PrefabItem b=a; b.name="upright-r"; b.local.position.x=4;
    PrefabItem c; c.name="span"; c.isTruss=true; c.truss=top; c.local={{-4,4.15,0},{0,0,0},{1,1,1}};
    pf.items={a,b,c}; out.push_back(pf); }
  { Prefab pf{"Backdrop + wings","Fondale con due quinte angolate",{}};
    pf.items.push_back({ElementKind::Fondale,"backdrop",{{0,0,-2},{0,0,0},{1,1,1}},{8,0.2,4.5}});
    pf.items.push_back({ElementKind::Quinta,"wing-l",{{-4.6,0,-1.2},{0,35,0},{1,1,1}},{1.5,0.1,3.5}});
    pf.items.push_back({ElementKind::Quinta,"wing-r",{{4.6,0,-1.2},{0,-35,0},{1,1,1}},{1.5,0.1,3.5}});
    out.push_back(pf); }
  { Prefab pf{"Stair + deck","Scala frontale su pedana h0.8",{}};
    pf.items.push_back({ElementKind::Pedana,"deck",{{0,0,-1},{0,0,0},{1,1,1}},{4,2,0.8}});
    pf.items.push_back({ElementKind::Scala,"stairs",{{0,0,1.2},{0,0,0},{1,1,1}},{1.5,2.2,0.8}});
    out.push_back(pf); }
  return out;
}
// Minimal JSON write/read for our own prefab format (no external deps).
static std::string esc(const std::string& s){ std::string o; for(char c:s){
  if(c=='"'||c=='\\') o+='\\'; if(c=='\n'){o+="\\n";continue;} o+=c; } return o; }
static std::string num(double v){ char b[64]; std::snprintf(b,sizeof b,"%.6g",v); return b; }
std::string prefabToJson(const Prefab& pf) {
  std::string s = "{\"name\":\""+esc(pf.name)+"\",\"description\":\""+esc(pf.description)+"\",\"items\":[";
  bool first=true;
  for (auto& it : pf.items) {
    if(!first) s+=","; first=false;
    s += "{\"kind\":\""+std::string(toString(it.kind))+"\",\"name\":\""+esc(it.name)+
         "\",\"isTruss\":"+(it.isTruss?"true":"false")+
         ",\"pos\":["+num(it.local.position.x)+","+num(it.local.position.y)+","+num(it.local.position.z)+
         "],\"rot\":["+num(it.local.rotationDeg.x)+","+num(it.local.rotationDeg.y)+","+num(it.local.rotationDeg.z)+
         "],\"size\":["+num(it.params.widthM)+","+num(it.params.depthM)+","+num(it.params.heightM)+
         "],\"trussLength\":"+num(it.truss.lengthM)+"}";
  }
  return s+"]}";
}
static bool jsonStr(const std::string& t, const std::string& key, size_t from, std::string& out, size_t* end=nullptr){
  auto k=t.find("\""+key+"\"",from); if(k==std::string::npos) return false;
  auto q=t.find('"',t.find(':',k)+1); if(q==std::string::npos) return false;
  out.clear(); for(size_t i=q+1;i<t.size();++i){ if(t[i]=='\\'&&i+1<t.size()){out+=t[++i];continue;}
    if(t[i]=='"'){ if(end)*end=i; return true;} out+=t[i]; } return false;
}
static bool jsonArr3(const std::string& t, const std::string& key, size_t from, Vec3& out){
  auto k=t.find("\""+key+"\"",from); if(k==std::string::npos) return false;
  auto b=t.find('[',k); if(b==std::string::npos) return false;
  double a=0,c=0,d=0; if(std::sscanf(t.c_str()+b,"[%lf,%lf,%lf]",&a,&c,&d)!=3) return false;
  out={a,c,d}; return true;
}
std::optional<Prefab> prefabFromJson(const std::string& text, std::string* error) {
  Prefab pf; size_t pos=0;
  if (!jsonStr(text,"name",0,pf.name,&pos)) { if(error)*error="missing name"; return std::nullopt; }
  jsonStr(text,"description",0,pf.description);
  size_t scan = text.find("\"items\""); if (scan==std::string::npos) scan=0;
  while (true) {
    std::string kind; size_t kend=0;
    if (!jsonStr(text,"kind",scan,kind,&kend)) break;
    PrefabItem it; auto k=elementKindFromString(kind); it.kind=k?*k:ElementKind::GenericBox;
    size_t itemEnd = text.find("\"kind\"",kend); if(itemEnd==std::string::npos) itemEnd=text.size();
    std::string chunk = text.substr(scan, itemEnd-scan);
    jsonStr(chunk,"name",0,it.name);
    it.isTruss = chunk.find("\"isTruss\":true")!=std::string::npos ||
                 chunk.find("\"isTruss\": true")!=std::string::npos;
    jsonArr3(chunk,"pos",0,it.local.position);
    jsonArr3(chunk,"rot",0,it.local.rotationDeg);
    Vec3 sz; if (jsonArr3(chunk,"size",0,sz)) { it.params.widthM=sz.x; it.params.depthM=sz.y; it.params.heightM=sz.z; }
    auto tl=chunk.find("\"trussLength\"");
    if (tl!=std::string::npos) std::sscanf(chunk.c_str()+chunk.find(':',tl)+1,"%lf",&it.truss.lengthM);
    pf.items.push_back(it); scan = kend;
    if (itemEnd>=text.size()) break;
  }
  if (pf.items.empty() && text.find("\"items\"")!=std::string::npos && text.find("[]")==std::string::npos) {
    if(error)*error="no items parsed"; return std::nullopt;
  }
  return pf;
}

// ------------------------------------------------------------- anchor/snap
std::vector<AnchorPoint> boxAnchors(std::uint64_t id, const Aabb& b, bool hang) {
  std::vector<AnchorPoint> out; if (!b.valid) return out;
  Vec3 c=b.center(), mn=b.min, mx=b.max;
  const char* names[8]={"corner-bl","corner-br","corner-tl","corner-tr","corner-blb","corner-brb","corner-tlb","corner-trb"};
  int i=0;
  for (double z:{mx.z,mn.z}) for (double y:{mn.y,mx.y}) for (double x:{mn.x,mx.x})
    out.push_back({id,names[i++],AnchorKind::Corner,{x,y,z},{0,y==mx.y?1.0:-1.0,0}});
  out.push_back({id,"center",AnchorKind::Center,c,{0,1,0}});
  out.push_back({id,"top",AnchorKind::Top,{c.x,mx.y,c.z},{0,1,0}});
  out.push_back({id,"front",AnchorKind::EdgeMid,{c.x,c.y,mx.z},{0,0,1}});
  out.push_back({id,"back",AnchorKind::EdgeMid,{c.x,c.y,mn.z},{0,0,-1}});
  out.push_back({id,"left",AnchorKind::EdgeMid,{mn.x,c.y,c.z},{-1,0,0}});
  out.push_back({id,"right",AnchorKind::EdgeMid,{mx.x,c.y,c.z},{1,0,0}});
  if (hang) out.push_back({id,"hang",AnchorKind::HangPoint,{c.x,mx.y+0.1,c.z},{0,1,0}});
  return out;
}
SnapResult solveSnap(Vec3 dragged, const std::vector<AnchorPoint>& anchors, const SnapSettings& s) {
  SnapResult best; best.point=dragged; double bestScore=1e18;
  if (s.useAnchors) for (auto& a:anchors) {
    double d=(a.world-dragged).length();
    if (d<=s.thresholdM && d*0.5<bestScore) { bestScore=d*0.5; best.point=a.world;
      best.source=SnapSource::Anchor; best.distanceM=d; best.anchorName=a.name; best.anchorObjectId=a.objectId; }
  }
  if (s.useAxisLines) for (auto& a:anchors) {
    // align x and/or z with an anchor (guide lines), keep dragged y
    for (int axis=0;axis<2;++axis) {
      Vec3 cand=dragged; double delta = axis==0? a.world.x-dragged.x : a.world.z-dragged.z;
      if (std::abs(delta)>s.thresholdM || std::abs(delta)<1e-9) continue;
      if (axis==0) cand.x=a.world.x; else cand.z=a.world.z;
      double d=std::abs(delta);
      if (d*0.8<bestScore) { bestScore=d*0.8; best.point=cand; best.source=SnapSource::AxisLine;
        best.distanceM=d; best.anchorName=a.name; best.anchorObjectId=a.objectId;
        best.guides.clear();
        Vec3 g0=a.world, g1=a.world; if(axis==0){g0.z-=3;g1.z+=3;}else{g0.x-=3;g1.x+=3;}
        best.guides.push_back({g0,g1});
      }
    }
  }
  if (s.useGrid && s.gridM>0) {
    Vec3 cand{std::round(dragged.x/s.gridM)*s.gridM, dragged.y,
              std::round(dragged.z/s.gridM)*s.gridM};
    double d=(cand-dragged).length();
    if (d<=s.thresholdM*1.5 && d<bestScore) { bestScore=d; best.point=cand;
      best.source=SnapSource::Grid; best.distanceM=d; best.guides.clear(); }
  }
  if (best.source==SnapSource::Anchor) best.guides.clear();
  return best;
}
double snapAngle(double deg, double step) {
  if (step<=0) return deg;
  double v=std::round(deg/step)*step;
  while (v>180) v-=360; while (v<=-180) v+=360;
  return v==0?0:v;
}
Transform snapTransform(const Transform& t, const SnapSettings& s) {
  Transform r=t;
  if (s.useGrid && s.gridM>0) {
    r.position.x=std::round(t.position.x/s.gridM)*s.gridM;
    r.position.z=std::round(t.position.z/s.gridM)*s.gridM;
  }
  r.rotationDeg.y=snapAngle(t.rotationDeg.y,s.angleStepDeg);
  return r;
}
Vec3 alignTranslation(const AnchorPoint& moving, const AnchorPoint& target) {
  return target.world - moving.world;
}
double solveCoincidences(std::vector<std::pair<std::uint64_t,Vec3>>& pos,
                         const std::vector<Coincidence>& cons, int iterations) {
  auto find=[&](std::uint64_t id)->Vec3*{ for(auto& p:pos) if(p.first==id) return &p.second; return nullptr; };
  for (int it=0;it<iterations;++it) for (auto& c:cons) {
    Vec3* pa=find(c.aObj); Vec3* pb=find(c.bObj); if(!pa||!pb) continue;
    Vec3 err=(*pb+c.bLocal)-(*pa+c.aLocal);
    if (c.aFixed && c.bFixed) continue;
    if (c.aFixed) *pb=*pb-err; else if (c.bFixed) *pa=*pa+err;
    else { *pa=*pa+err*0.5; *pb=*pb-err*0.5; }
  }
  double residual=0;
  for (auto& c:cons) { Vec3* pa=find(c.aObj); Vec3* pb=find(c.bObj); if(!pa||!pb) continue;
    residual=std::max(residual, ((*pb+c.bLocal)-(*pa+c.aLocal)).length()); }
  return residual;
}

// ------------------------------------------------------------ distribution
std::vector<Placement> distributeLinear(Vec3 start, Vec3 step, int count) {
  std::vector<Placement> o; for(int i=0;i<std::max(0,count);++i) o.push_back({start+step*i,0,i}); return o;
}
std::vector<Placement> distributeSpan(Vec3 a, Vec3 b, int count) {
  std::vector<Placement> o; if(count<=0) return o;
  for(int i=0;i<count;++i){ double f=count==1?0:(double)i/(count-1);
    o.push_back({{lerp(a.x,b.x,f),lerp(a.y,b.y,f),lerp(a.z,b.z,f)},0,i}); } return o;
}
static double facingYaw(ArcFacing f, double angDeg, double fixed) {
  // yaw 0 faces +z (audience). Position angle measured from +x toward +z.
  switch(f){ case ArcFacing::Inward: return -angDeg-90; case ArcFacing::Outward: return -angDeg+90;
             case ArcFacing::Tangent: return -angDeg; default: return fixed; }
}
std::vector<Placement> distributeArc(Vec3 c,double r,double a0,double a1,int count,ArcFacing f,double fixed){
  std::vector<Placement> o; if(count<=0) return o;
  for(int i=0;i<count;++i){ double ang=count==1?(a0+a1)/2:lerp(a0,a1,(double)i/(count-1));
    double rad=deg2rad(ang);
    o.push_back({{c.x+r*std::cos(rad),c.y,c.z+r*std::sin(rad)},facingYaw(f,ang,fixed),i}); } return o;
}
std::vector<Placement> distributeCircle(Vec3 c,double r,int count,ArcFacing f,double phase){
  std::vector<Placement> o; if(count<=0) return o;
  for(int i=0;i<count;++i){ double ang=phase+360.0*i/count; double rad=deg2rad(ang);
    o.push_back({{c.x+r*std::cos(rad),c.y,c.z+r*std::sin(rad)},facingYaw(f,ang,0),i}); } return o;
}
std::vector<Placement> distributeGrid(Vec3 origin,int cols,int rows,double dx,double dz,bool serp){
  std::vector<Placement> o; int idx=0;
  for(int r=0;r<std::max(0,rows);++r) for(int ci=0;ci<std::max(0,cols);++ci){
    int c=(serp&&r%2)?cols-1-ci:ci;
    o.push_back({{origin.x+c*dx,origin.y,origin.z+r*dz},0,idx++}); }
  return o;
}
std::vector<Placement> distributePolyline(const std::vector<Vec3>& path,int count){
  std::vector<Placement> o; if(path.size()<2||count<=0) return o;
  std::vector<double> cum{0}; double total=0;
  for(size_t i=1;i<path.size();++i){ total+=(path[i]-path[i-1]).length(); cum.push_back(total); }
  for(int i=0;i<count;++i){ double d=count==1?0:total*i/(count-1);
    size_t seg=1; while(seg<cum.size()-1&&cum[seg]<d) ++seg;
    double segLen=cum[seg]-cum[seg-1]; double f=segLen>1e-9?(d-cum[seg-1])/segLen:0;
    Vec3 a=path[seg-1],b=path[seg];
    double yaw=rad2deg(std::atan2(b.x-a.x,b.z-a.z));
    o.push_back({{lerp(a.x,b.x,f),lerp(a.y,b.y,f),lerp(a.z,b.z,f)},yaw,i}); }
  return o;
}
std::vector<Placement> mirrorPlacements(const std::vector<Placement>& in,double mx){
  std::vector<Placement> o=in;
  for(auto& p:o){ p.position.x=2*mx-p.position.x; p.rotationYDeg=-p.rotationYDeg; } return o;
}

// ------------------------------------------------------------- ortho views
OrthoBasis orthoBasis(OrthoView v){
  switch(v){
    case OrthoView::Top:    return {{1,0,0},{0,0,-1},{0,1,0}};   // upstage up on page
    case OrthoView::Bottom: return {{1,0,0},{0,0,1},{0,-1,0}};
    case OrthoView::Front:  return {{1,0,0},{0,1,0},{0,0,1}};
    case OrthoView::Back:   return {{-1,0,0},{0,1,0},{0,0,-1}};
    case OrthoView::Left:   return {{0,0,1},{0,1,0},{-1,0,0}};
    case OrthoView::Right:  return {{0,0,-1},{0,1,0},{1,0,0}};
    case OrthoView::Isometric: {
      Vec3 d=Vec3{1,1,1}.normalized();
      Vec3 u=cross({0,1,0},d).normalized(); Vec3 vv=cross(d,u);
      return {u,vv,d}; }
  } return {{1,0,0},{0,1,0},{0,0,1}};
}
Projected projectOrtho(Vec3 p,OrthoView v){ auto b=orthoBasis(v);
  return {{p.dot(b.u),p.dot(b.v)},p.dot(b.depth)}; }
Vec3 unprojectOrtho(Vec2 s,double depth,OrthoView v){ auto b=orthoBasis(v);
  return b.u*s.x + b.v*s.y + b.depth*depth; }
ViewFit fitOrtho(const Aabb& bounds,OrthoView view,double wPx,double hPx,double margin){
  ViewFit f; f.view=view; if(!bounds.valid){ f.offsetPx={wPx/2,hPx/2}; return f; }
  Vec2 mn{1e18,1e18},mx{-1e18,-1e18};
  for(double x:{bounds.min.x,bounds.max.x})for(double y:{bounds.min.y,bounds.max.y})
   for(double z:{bounds.min.z,bounds.max.z}){ auto pr=projectOrtho({x,y,z},view);
     mn.x=std::min(mn.x,pr.screen.x);mn.y=std::min(mn.y,pr.screen.y);
     mx.x=std::max(mx.x,pr.screen.x);mx.y=std::max(mx.y,pr.screen.y); }
  double sw=std::max(0.01,mx.x-mn.x), sh=std::max(0.01,mx.y-mn.y);
  f.scalePxPerM=std::min((wPx-2*margin)/sw,(hPx-2*margin)/sh);
  Vec2 c{(mn.x+mx.x)/2,(mn.y+mx.y)/2};
  f.offsetPx={wPx/2-c.x*f.scalePxPerM, hPx/2+c.y*f.scalePxPerM}; // y flipped for px
  return f;
}
Vec2 applyFit(const ViewFit& f,Vec3 p){ auto pr=projectOrtho(p,f.view);
  return {f.offsetPx.x+pr.screen.x*f.scalePxPerM, f.offsetPx.y-pr.screen.y*f.scalePxPerM}; }
Vec3 pickOrtho(const ViewFit& f,Vec2 px,double depth){
  Vec2 s{(px.x-f.offsetPx.x)/f.scalePxPerM, (f.offsetPx.y-px.y)/f.scalePxPerM};
  return unprojectOrtho(s,depth,f.view);
}
DimensionLine dimensionLine(Vec3 a,Vec3 b,OrthoView view,const ViewFit& fit){
  DimensionLine d; d.a=applyFit(fit,a); d.b=applyFit(fit,b);
  d.lengthM=(b-a).length(); d.labelPos={(d.a.x+d.b.x)/2,(d.a.y+d.b.y)/2-8};
  char buf[32]; std::snprintf(buf,sizeof buf,"%.2f m",d.lengthM); d.label=buf;
  (void)view; return d;
}

// ----------------------------------------------------------------- cameras
bool CameraBook::save(Camera2 cam){ if(cam.name.empty()) return false;
  for(auto& c:cams_) if(c.name==cam.name){c=cam;return true;}
  cams_.push_back(std::move(cam)); return true; }
bool CameraBook::remove(const std::string& n){
  auto it=std::remove_if(cams_.begin(),cams_.end(),[&](auto& c){return c.name==n;});
  bool had=it!=cams_.end(); cams_.erase(it,cams_.end()); return had; }
const Camera2* CameraBook::find(const std::string& n) const {
  for(auto& c:cams_) if(c.name==n) return &c; return nullptr; }
std::vector<Camera2> CameraBook::standardViews(const Aabb& scene) const {
  Vec3 c=scene.valid?scene.center():Vec3{0,1.5,0};
  Vec3 sz=scene.valid?scene.size():Vec3{10,5,6};
  double d=std::max(sz.x,sz.z)*1.4+6;
  return {{"FOH",{c.x,c.y+2.5,c.z+d},c,45,0},
          {"Front",{c.x,c.y,c.z+d},c,40,0},
          {"Top",{c.x,c.y+d,c.z+0.01},c,40,0},
          {"Side",{c.x+d,c.y+1,c.z},c,40,0},
          {"Iso",{c.x+d*0.7,c.y+d*0.55,c.z+d*0.7},c,42,0},
          {"Stage left wing",{c.x-sz.x/2-1,1.7,c.z},c,55,0}};
}
std::string CameraBook::toJson() const {
  std::string s="{\"cameras\":["; bool first=true;
  for(auto& c:cams_){ if(!first)s+=","; first=false;
    s+="{\"name\":\""+esc(c.name)+"\",\"pos\":["+num(c.position.x)+","+num(c.position.y)+","+num(c.position.z)+
       "],\"target\":["+num(c.target.x)+","+num(c.target.y)+","+num(c.target.z)+
       "],\"fov\":"+num(c.fovDeg)+",\"roll\":"+num(c.rollDeg)+"}"; }
  return s+"]}";
}
bool CameraBook::fromJson(const std::string& text,std::string* error){
  std::vector<Camera2> parsed; size_t scan=0;
  while(true){ Camera2 c; size_t end=0;
    if(!jsonStr(text,"name",scan,c.name,&end)) break;
    size_t next=text.find("\"name\"",end); if(next==std::string::npos) next=text.size();
    std::string chunk=text.substr(scan,next-scan);
    jsonArr3(chunk,"pos",0,c.position); jsonArr3(chunk,"target",0,c.target);
    auto fv=chunk.find("\"fov\""); if(fv!=std::string::npos) std::sscanf(chunk.c_str()+chunk.find(':',fv)+1,"%lf",&c.fovDeg);
    auto rv=chunk.find("\"roll\""); if(rv!=std::string::npos) std::sscanf(chunk.c_str()+chunk.find(':',rv)+1,"%lf",&c.rollDeg);
    parsed.push_back(c); scan=end; if(next>=text.size()) break;
  }
  if(parsed.empty()){ if(error)*error="no cameras"; return false; }
  cams_=std::move(parsed); return true;
}
static double smooth(double t){ t=clamp01(t); return t*t*(3-2*t); }
Camera2 interpolateCamera(const Camera2& a,const Camera2& b,double t){
  double s=smooth(t); Camera2 c; c.name=b.name;
  c.position={lerp(a.position.x,b.position.x,s),lerp(a.position.y,b.position.y,s),lerp(a.position.z,b.position.z,s)};
  c.target={lerp(a.target.x,b.target.x,s),lerp(a.target.y,b.target.y,s),lerp(a.target.z,b.target.z,s)};
  c.fovDeg=lerp(a.fovDeg,b.fovDeg,s); c.rollDeg=lerp(a.rollDeg,b.rollDeg,s); return c;
}
Camera2 orbitCamera(const Camera2& c,double yawDeg,double pitchDeg){
  Camera2 r=c; Vec3 off=c.position-c.target; double dist=off.length(); if(dist<1e-6) return r;
  double yaw=std::atan2(off.x,off.z)+deg2rad(yawDeg);
  double pitch=std::asin(clampd(off.y/dist,-1,1))+deg2rad(pitchDeg);
  pitch=clampd(pitch,deg2rad(-85),deg2rad(85));
  r.position=c.target+Vec3{dist*std::cos(pitch)*std::sin(yaw),dist*std::sin(pitch),
                           dist*std::cos(pitch)*std::cos(yaw)};
  return r;
}
Camera2 dollyCamera(const Camera2& c,double factor){
  Camera2 r=c; double f=clampd(factor,0.05,20);
  r.position=c.target+(c.position-c.target)*(1.0/f); return r;
}
Camera2 panCamera(const Camera2& c,double rightM,double upM){
  Camera2 r=c; Vec3 fwd=c.forward();
  Vec3 right=cross(fwd,{0,1,0}).normalized(); if(right.length()<1e-6) right={1,0,0};
  Vec3 up=cross(right,fwd);
  Vec3 delta=right*rightM+up*upM; r.position=c.position+delta; r.target=c.target+delta; return r;
}
std::optional<PerspectivePoint> projectPerspective(const Camera2& c,Vec3 p,double aspect){
  Vec3 fwd=c.forward(); if(fwd.length()<1e-9) return std::nullopt;
  Vec3 right=cross(fwd,{0,1,0}).normalized(); if(right.length()<1e-6) right={1,0,0};
  Vec3 up=cross(right,fwd);
  Vec3 rel=p-c.position; double depth=rel.dot(fwd);
  if(depth<=0.05) return std::nullopt;
  double tanHalf=std::tan(deg2rad(clampd(c.fovDeg,5,170))/2);
  double x=rel.dot(right)/(depth*tanHalf*std::max(0.1,aspect));
  double y=rel.dot(up)/(depth*tanHalf);
  if (c.rollDeg!=0){ double cr=std::cos(deg2rad(c.rollDeg)),sr=std::sin(deg2rad(c.rollDeg));
    double rx=x*cr-y*sr, ry=x*sr+y*cr; x=rx; y=ry; }
  return PerspectivePoint{{x,y},depth};
}
} // namespace lumen::stage2

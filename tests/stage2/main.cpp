// stage2 tests: numeric checks + surface-grid benchmark. No deps.
#include "lumen/stage2/stage.hpp"
#include "lumen/stage2/optical.hpp"
#include "lumen/stage2/assets.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
using namespace lumen::stage2;
static int checks=0, fails=0;
#define CHECK(cond,msg) do{++checks; if(!(cond)){++fails; std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,msg);}}while(0)
#define NEAR(a,b,tol,msg) CHECK(std::abs((a)-(b))<=(tol),msg)
static bool contains(const std::string& s,const std::string& w){return s.find(w)!=std::string::npos;}

int main(){
  // ---- truss
  { BoxTrussParams p; p.lengthM=3; auto s=generateBoxTruss(p);
    CHECK(s.bayCount==6,"truss bays 3m/0.5");
    int chords=0; for(auto& m:s.members) if(m.kind==TrussMemberKind::Chord)++chords;
    CHECK(chords==4,"box truss 4 chords");
    NEAR(s.bounds.size().x,3.08,0.02,"truss length bounds incl connectors");
    NEAR(s.bounds.size().y,0.30,1e-9,"truss section height");
    NEAR(s.nominalMassKg,19.5,1e-9,"nominal mass annotation");
    CHECK(s.tubeLengthM>12,"tube length > chords alone");
    Transform t; t.position={1,2,3}; t.rotationDeg={0,90,0};
    auto r=generateBoxTruss(p,t);
    CHECK(r.bounds.size().z>2.9&&r.bounds.size().x<0.5,"rotated truss extends in z");
    auto split=splitIntoStock(7.3);
    double sum=split.remainderM; for(double x:split.piecesM)sum+=x;
    NEAR(sum,7.3,1e-9,"stock split sums"); CHECK(split.piecesM.size()==4,"stock greedy 3+3+1+0.25");
    auto corner=generateCorner(CornerKind::SixWayCube,p);
    CHECK(corner.stubDirections.size()==6,"6-way corner");
    CHECK(generateCorner(CornerKind::ThreeWayT,p).stubDirections.size()==3,"T corner");
    auto run=generateTrussRun({{0,4,-2},{6,4,-2},{6,4,2}},p);
    CHECK(run.segments.size()==2&&run.corners.size()==1,"truss run L shape");
    NEAR(run.totalLengthM,10,1e-9,"run length");
    auto load=annotateLoad({0,4,0},300,"mover");
    CHECK(load.severity01==1&&load.color.r==1,"over-threshold load red");
    CHECK(contains(load.disclaimer,"not a rigging"),"load disclaimer visual only");
    CHECK(annotateLoad({},50,"x").color.g>0.8,"light load green"); }

  // ---- stage elements
  { auto ped=generateElement(ElementKind::Pedana,{2,1,0.4});
    NEAR(ped.topHeightM,0.4,1e-9,"pedana top"); NEAR(ped.footprintAreaM2,2,1e-9,"pedana area");
    CHECK(ped.parts.size()>=6,"pedana deck+legs+skirt");
    NEAR(ped.bounds.max.y,0.4,1e-6,"pedana bounds top");
    auto scala=generateElement(ElementKind::Scala,{1.2,2.2,0.8});
    CHECK(scala.stepCount==5,"scala steps ceil(0.8/0.19)=5");
    CHECK(scala.riserM<=0.19+1e-9,"riser <=19cm");
    NEAR(scala.riserM*scala.stepCount,0.8,1e-9,"risers sum to height");
    auto rampa=generateElement(ElementKind::Rampa,{1.2,3,0.6});
    NEAR(rampa.slopeDeg,std::atan2(0.6,3)*180/3.141592653589793,1e-6,"ramp slope angle");
    NEAR(rampa.slopeLengthM,std::hypot(3,0.6),1e-9,"ramp slope length");
    auto quinta=generateElement(ElementKind::Quinta,{1.5,0.1,3});
    CHECK(quinta.topHeightM==0&&quinta.bounds.max.y>2.9,"quinta vertical");
    auto fond=generateElement(ElementKind::Fondale,{8,0.2,4.5});
    CHECK((int)fond.parts.size()>=12,"fondale pleats");
    CHECK(elementKindFromString("scala")==ElementKind::Scala,"IT name scala");
    CHECK(elementKindFromString("backdrop")==ElementKind::Fondale,"EN backdrop");
    CHECK(findElement("pedana").has_value(),"catalog find pedana");
    CHECK(elementCatalog().size()==6,"catalog size"); }

  // ---- prefab
  { auto prefs=builtinPrefabs(); CHECK(prefs.size()==4,"builtin prefabs");
    Transform at; at.position={10,0,5};
    auto inst=instantiatePrefab(prefs[2],at);
    CHECK(inst.items.size()==3,"backdrop+wings items");
    CHECK(inst.bounds.center().x>8&&inst.bounds.center().x<12,"prefab placed at offset");
    auto mir=instantiatePrefab(prefs[0],{},true);
    bool stairLeft=false; for(auto& i:mir.items) if(i.name=="stairs") stairLeft=i.world.position.x<0;
    CHECK(stairLeft,"mirror flips stair side");
    std::string js=prefabToJson(prefs[1]);
    auto back=prefabFromJson(js);
    CHECK(back&&back->name==prefs[1].name&&back->items.size()==3,"prefab json roundtrip");
    CHECK(back&&back->items[0].isTruss,"prefab json truss flag");
    CHECK(!prefabFromJson("{}").has_value(),"prefab json rejects empty"); }

  // ---- anchor/snap solver
  { Aabb b; b.expand(Vec3{-1,0,-1}); b.expand(Vec3{1,2,1});
    auto anchors=boxAnchors(7,b,true);
    CHECK(anchors.size()==15,"box anchors 8+6+hang");
    SnapSettings s; s.thresholdM=0.2;
    auto snap=solveSnap({1.05,2.02,0.95},anchors,s);
    CHECK(snap.source==SnapSource::Anchor&&snap.anchorObjectId==7,"anchor snap wins");
    NEAR(snap.point.x,1,1e-9,"snapped to corner x");
    auto grid=solveSnap({0.31,0,0.62},{},s);
    CHECK(grid.source==SnapSource::Grid,"grid snap fallback");
    NEAR(grid.point.x,0.25,1e-9,"grid x"); NEAR(grid.point.z,0.5,1e-9,"grid z");
    auto axis=solveSnap({1.08,0.5,-3},anchors,s);
    CHECK(axis.source==SnapSource::AxisLine&&!axis.guides.empty(),"axis line snap + guide");
    NEAR(snapAngle(44,15),45,1e-9,"angle snap"); NEAR(snapAngle(190,15),-165,1e-9,"angle wrap");
    Transform t; t.position={0.31,1,0.62}; t.rotationDeg={0,44,0};
    auto st=snapTransform(t,s);
    NEAR(st.position.x,0.25,1e-9,"snapTransform pos"); NEAR(st.rotationDeg.y,45,1e-9,"snapTransform yaw");
    std::vector<std::pair<std::uint64_t,Vec3>> pos={{1,{0,0,0}},{2,{5,0,0}},{3,{5,5,0}}};
    std::vector<Coincidence> cons={{1,2,{1,0,0},{-1,0,0},true,false},
                                   {2,3,{0,1,0},{0,-1,0},false,false}};
    double resid=solveCoincidences(pos,cons);
    CHECK(resid<1e-6,"coincidence solver residual");
    NEAR(pos[1].second.x,2,1e-6,"coincidence moved obj2"); }

  // ---- distribution
  { auto lin=distributeLinear({0,0,0},{1,0,0},4);
    CHECK(lin.size()==4&&lin[3].position.x==3,"linear array");
    auto span=distributeSpan({-2,0,0},{2,0,0},5);
    NEAR(span[2].position.x,0,1e-9,"span centre"); NEAR(span[4].position.x,2,1e-9,"span endpoint");
    auto arc=distributeArc({0,0,0},5,0,180,3,ArcFacing::Inward);
    NEAR(arc[1].position.z,5,1e-9,"arc midpoint radius");
    for(auto& p:arc) NEAR(std::hypot(p.position.x,p.position.z),5,1e-9,"arc on radius");
    auto circ=distributeCircle({1,2,3},2,8);
    CHECK(circ.size()==8,"circle count");
    NEAR((circ[0].position-circ[4].position).length(),4,1e-9,"circle diameter");
    auto grid=distributeGrid({0,0,0},3,2,1,2,true);
    CHECK(grid.size()==6,"grid count");
    NEAR(grid[3].position.x,2,1e-9,"serpentine row reversed");
    auto poly=distributePolyline({{0,0,0},{3,0,0},{3,0,4}},8); // total 7m, 1m steps
    NEAR(poly[3].position.x,3,1e-9,"polyline corner at 3m");
    NEAR(poly[7].position.z,4,1e-9,"polyline end");
    auto mir=mirrorPlacements(lin,0);
    NEAR(mir[3].position.x,-3,1e-9,"mirror placements"); }

  // ---- ortho projections + cameras
  { auto top=projectOrtho({2,3,4},OrthoView::Top);
    NEAR(top.screen.x,2,1e-9,"top x"); NEAR(top.screen.y,-4,1e-9,"top y=-z upstage up");
    NEAR(top.depth,3,1e-9,"top depth=y");
    for(auto v:{OrthoView::Top,OrthoView::Front,OrthoView::Back,OrthoView::Left,
                OrthoView::Right,OrthoView::Bottom,OrthoView::Isometric}){
      Vec3 p{1.5,-2,3.25}; auto pr=projectOrtho(p,v);
      Vec3 back=unprojectOrtho(pr.screen,pr.depth,v);
      CHECK((back-p).length()<1e-9,"ortho roundtrip all views");
    }
    Aabb scene; scene.expand(Vec3{-5,0,-3}); scene.expand(Vec3{5,4,3});
    auto fit=fitOrtho(scene,OrthoView::Top,1000,600);
    Vec2 px=applyFit(fit,{5,0,3});
    CHECK(px.x<=1000-20&&px.x>500,"fit inside viewport");
    Vec3 picked=pickOrtho(fit,px,0);
    NEAR(picked.x,5,1e-6,"pick inverse x"); NEAR(picked.z,3,1e-6,"pick inverse z");
    auto dim=dimensionLine({-5,0,0},{5,0,0},OrthoView::Top,fit);
    NEAR(dim.lengthM,10,1e-9,"dimension length"); CHECK(contains(dim.label,"10.00"),"dimension label");
    CameraBook book;
    CHECK(book.save({"FOH",{0,3,14},{0,1.5,0},45,0}),"camera save");
    CHECK(book.save({"FOH",{0,4,16},{0,1.5,0},40,0})&&book.all().size()==1,"camera upsert");
    auto std=book.standardViews(scene);
    CHECK(std.size()==6,"standard views");
    std::string js=book.toJson(); CameraBook book2;
    CHECK(book2.fromJson(js)&&book2.find("FOH"),"camera json roundtrip");
    NEAR(book2.find("FOH")->position.z,16,1e-6,"camera json value");
    Camera2 a{"a",{0,2,12},{0,1,0},45,0}, b{"b",{10,2,12},{0,1,0},30,0};
    auto mid=interpolateCamera(a,b,0.5);
    NEAR(mid.position.x,5,1e-9,"camera interp midpoint");
    NEAR(interpolateCamera(a,b,0).position.x,0,1e-9,"interp t0");
    auto orb=orbitCamera(a,90,0);
    NEAR(orb.distanceM(),a.distanceM(),1e-6,"orbit keeps distance");
    CHECK(std::abs(orb.position.x)>10,"orbit yaw moves sideways");
    CHECK(dollyCamera(a,2).distanceM()<a.distanceM()*0.51,"dolly closer");
    auto pan=panCamera(a,2,0);
    NEAR((pan.target-a.target).length(),2,1e-6,"pan moves target");
    auto pp=projectPerspective(a,{0,1,0});
    CHECK(pp&&std::abs(pp->ndc.x)<1e-6&&std::abs(pp->ndc.y)<0.2,"perspective centre-ish");
    CHECK(!projectPerspective(a,{0,2,20}).has_value(),"behind camera rejected"); }

  // ---- shadow approximation
  { Aabb box; box.expand(Vec3{-0.5,1,-0.5}); box.expand(Vec3{0.5,3,0.5});
    std::vector<Occluder> occ{Occluder::aabb(box)};
    NEAR(shadowTransmittance({0,6,0},{0,0,0},occ),0,1e-9,"full shadow through box");
    NEAR(shadowTransmittance({0,6,0},{3,0,0},occ),1,1e-9,"clear line lit");
    std::vector<Occluder> glass{Occluder::aabb(box,0.4)};
    NEAR(shadowTransmittance({0,6,0},{0,0,0},glass),0.6,1e-9,"translucent occluder");
    std::vector<Occluder> sph{Occluder::sphere({0,3,0},0.5)};
    CHECK(segmentOccluderHit({0,6,0},{0,0,0},sph[0]).has_value(),"sphere hit");
    NEAR(*segmentOccluderHit({0,6,0},{0,0,0},sph[0]),(6-3.5)/6,1e-6,"sphere hit t");
    double soft=softShadowTransmittance({0,6,0},{0.9,0,0},occ,0.35,9);
    CHECK(soft>0&&soft<1,"soft shadow penumbra partial");
    NEAR(shadowTransmittance({0,6,0},{0,0,0},{}),1,1e-9,"no occluders lit"); }

  // ---- surface illumination grid
  { SurfacePlane floor; floor.origin={0,0,0}; floor.widthM=10; floor.depthM=6;
    BeamSource spot; spot.position={0,6,0}; spot.direction={0,-1,0};
    spot.beamAngleDeg=20; spot.fieldAngleDeg=30; spot.intensity=36; // ~1.0 at floor centre
    auto g=computeSurfaceGrid(floor,41,25,{spot});
    double centre=luminance(g.at(20,12));
    NEAR(centre,1.0,0.08,"centre ~ intensity/d^2");
    CHECK(g.maxLum>=centre-1e-9,"hotspot is max");
    CHECK(g.litFraction>0.05&&g.litFraction<0.6,"lit fraction partial");
    CHECK(g.uniformity>0&&g.uniformity<1,"uniformity in range");
    ColorRgb corner=illuminatePoint({-5,0,-3},{0,1,0},{spot});
    NEAR(luminance(corner),0,1e-9,"outside cone dark");
    // inverse square: half distance -> 4x
    BeamSource near=spot; near.position={0,3,0};
    double ratio=luminance(illuminatePoint({0,0,0},{0,1,0},{near}))/
                 luminance(illuminatePoint({0,0,0},{0,1,0},{spot}));
    NEAR(ratio,4,0.01,"inverse square law");
    // shadowed centre
    Aabb box; box.expand(Vec3{-0.5,2,-0.5}); box.expand(Vec3{0.5,4,0.5});
    auto gs=computeSurfaceGrid(floor,21,13,{spot},{Occluder::aabb(box)});
    NEAR(luminance(gs.at(10,6)),0,1e-9,"occluder shadows grid centre");
    // two sources add
    BeamSource spot2=spot; spot2.position={2,6,0}; spot2.direction={-2,-6,0};
    double both=luminance(illuminatePoint({0,0,0},{0,1,0},{spot,spot2}));
    CHECK(both>centre*1.5,"sources accumulate");
    // benchmark: 128x96 grid, 12 sources, 4 occluders
    std::vector<BeamSource> many;
    for(int i=0;i<12;++i){ BeamSource s=spot; s.position={-5.5+i,6,-2};
      s.direction={0,-1,0.3}; s.color={1,0.8,0.6}; many.push_back(s); }
    std::vector<Occluder> occs;
    for(int i=0;i<4;++i){ Aabb bb; bb.expand(Vec3{-4.0+i*2,1,-1}); bb.expand(Vec3{-3.4+i*2,3,0});
      occs.push_back(Occluder::aabb(bb)); }
    auto t0=std::chrono::steady_clock::now();
    auto bench=computeSurfaceGrid(floor,128,96,many,occs);
    auto t1=std::chrono::steady_clock::now();
    double ms=std::chrono::duration<double,std::milli>(t1-t0).count();
    std::printf("benchmark surface grid 128x96, 12 sources, 4 occluders: %.2f ms (maxLum=%.3f lit=%.2f)\n",
                ms,bench.maxLum,bench.litFraction);
    CHECK(bench.cells.size()==128u*96u,"benchmark grid size");
    CHECK(ms<5000,"benchmark sane bound"); }

  // ---- bloom/exposure/tonemap
  { PostParams p;
    NEAR(tonemapScalar(0,TonemapCurve::AcesApprox),0,1e-9,"tonemap black");
    CHECK(tonemapScalar(0.5,TonemapCurve::AcesApprox)<tonemapScalar(2,TonemapCurve::AcesApprox),
          "tonemap monotonic");
    CHECK(tonemapScalar(100,TonemapCurve::Reinhard)<1,"reinhard bounded");
    ColorRgb white=tonemap({10,10,10},p);
    CHECK(white.r>0.9&&white.r<=1,"HDR white maps near 1");
    ColorRgb black=tonemap({0,0,0},p); NEAR(black.r,0,1e-9,"black stays black");
    PostParams bright=p; bright.exposureEv=2;
    CHECK(luminance(tonemap({0.2,0.2,0.2},bright))>luminance(tonemap({0.2,0.2,0.2},p)),
          "+2EV brighter");
    NEAR(bloomWeight(0,p),0,1e-9,"no bloom in dark");
    NEAR(bloomWeight(5,p),1,1e-9,"full bloom in highlights");
    CHECK(luminance(bloomContribution({5,5,5},p))>0,"bloom contribution positive");
    NEAR(autoExposureEv(0.18),0,1e-9,"auto exposure at grey");
    CHECK(autoExposureEv(0.045)>1.9,"dark scene +EV");
    NEAR(autoExposureEv(1e-12),4,1e-9,"auto exposure clamped"); }

  // ---- haze
  { HazeParams h; h.density01=0.5;
    NEAR(hazeTransmittance(0,h),1,1e-9,"haze zero distance");
    CHECK(hazeTransmittance(20,h)<hazeTransmittance(5,h),"haze decays with distance");
    HazeParams none=h; none.density01=0;
    NEAR(hazeTransmittance(100,none),1,1e-9,"no haze clear");
    CHECK(phaseHG(1,0.5)>phaseHG(-1,0.5),"forward scattering peak");
    NEAR(phaseHG(0,0),1/(4*3.141592653589793),1e-9,"isotropic phase");
    double vis=hazeBeamVisibility({0,1.6,10},{0,0.1,-1},20,{0,6,-2},{0,-1,0.25},8,50,h,64);
    CHECK(vis>0,"beam visible in haze");
    CHECK(hazeBeamVisibility({0,1.6,10},{0,0.1,-1},20,{0,6,-2},{0,-1,0.25},8,50,none,64)==0,
          "no haze no beam");
    ColorRgb fog=hazeFogBlend({0,0,0},1000,h);
    NEAR(fog.r,h.hazeColor.r,0.05,"far fog -> haze colour"); }

  // ---- gobo procedural
  { for(auto pat:{GoboPattern::Open,GoboPattern::Dots,GoboPattern::Breakup,GoboPattern::Lines,
                  GoboPattern::Grid,GoboPattern::Star,GoboPattern::Rings,
                  GoboPattern::Triangles,GoboPattern::Leaves}){
      auto tex=generateGobo(pat,96,3);
      CHECK(tex.coverage>0.02&&tex.coverage<=1,"gobo coverage sane");
      CHECK(sampleGobo(tex,2,0)==0,"outside disc dark");
    }
    auto open=generateGobo(GoboPattern::Open,64);
    NEAR(sampleGobo(open,0,0),1,1e-6,"open gobo centre");
    auto a=generateGobo(GoboPattern::Breakup,64,42), b=generateGobo(GoboPattern::Breakup,64,42);
    CHECK(a.texels==b.texels,"gobo deterministic seed");
    auto c=generateGobo(GoboPattern::Breakup,64,43);
    CHECK(a.texels!=c.texels,"gobo seed changes pattern");
    auto lines=generateGobo(GoboPattern::Lines,128);
    double s0=sampleGobo(lines,0.1,0,0), s90=sampleGobo(lines,0,0.1,90);
    NEAR(s0,s90,0.05,"gobo rotation symmetry");
    BeamSource s; s.position={0,6,0}; s.direction={0,-1,0}; s.fieldAngleDeg=30; s.goboIndex=0;
    CHECK(goboModulation(s,{0,0,0},open)>0.9,"gobo modulation centre"); }

  // ---- prism + color wheel
  { auto subs=prismSplit({0,-1,0},6,10,0);
    CHECK(subs.size()==6,"prism 6 facets");
    double total=0; for(auto& sb:subs){ total+=sb.intensityScale;
      NEAR(sb.direction.length(),1,1e-9,"sub-beam unit");
      double ang=std::acos(std::clamp(-sb.direction.y,-1.0,1.0))*180/3.141592653589793;
      NEAR(ang,10,0.01,"sub-beam on spread cone"); }
    NEAR(total,1,1e-9,"prism conserves intensity");
    CHECK(prismSplit({0,-1,0},0,10).size()==1,"no prism single beam");
    BeamSource s; s.prismFacets=8; s.intensity=80;
    auto expanded=expandPrism(s); CHECK(expanded.size()==8,"expand prism sources");
    double sumI=0; for(auto& e:expanded)sumI+=e.intensity; NEAR(sumI,80,1e-9,"expanded intensity sum");
    auto wheel=ColorWheel::standard();
    CHECK(wheel.slots.size()==10,"wheel slots");
    ColorRgb red=wheel.colorAt(1.0/10);
    CHECK(red.r>0.9&&red.g<0.2,"wheel red slot");
    ColorRgb split=wheel.colorAt(1.5/10);
    CHECK(split.r>0.9&&split.g>0.1&&split.g<0.55,"split colour blend");
    NEAR(wheel.snapPosition(0.14),0.1,1e-9,"wheel snap");
    NEAR(wheel.advance(0.9,60,0.2),0.1,1e-9,"wheel spin wraps"); }

  // ---- multipixel
  { PixelMapParams bar; bar.layout=PixelLayout::Bar; bar.countX=10; bar.pitchM=0.1;
    auto px=mapPixels(bar,PixelPattern::GradientX,{1,0,0},{0,0,1});
    CHECK(px.size()==10,"bar pixels");
    CHECK(px.front().color.r>0.9&&px.back().color.b>0.9,"gradient ends");
    CHECK(px[1].dmxOffset==3,"dmx offset rgb");
    NEAR(px.back().localPos.x-px.front().localPos.x,0.9,1e-9,"bar span");
    PixelMapParams mat; mat.layout=PixelLayout::MatrixSerpentine; mat.countX=4; mat.countY=3;
    auto mp=pixelLayout(mat);
    CHECK(mp.size()==12,"matrix pixels");
    // serpentine: 5th DMX pixel is geometric row1 col3 (x max)
    CHECK(mp[4].localPos.x>mp[5].localPos.x,"serpentine order");
    auto chase=mapPixels(bar,PixelPattern::Chase,{1,1,1},{0,0,0},0.0);
    CHECK(chase.front().intensity>chase[5].intensity,"chase head brighter");
    auto rainbow=mapPixels(bar,PixelPattern::Rainbow,{1,1,1},{0,0,0});
    CHECK(rainbow[3].color.g>0.5,"rainbow mid green-ish");
    CHECK(pixelPowerW(px,3)>0&&pixelPowerW(px,3)<=30,"pixel power estimate");
    PixelMapParams ring; ring.layout=PixelLayout::Ring; ring.countX=8; ring.radiusM=0.3;
    auto rp=pixelLayout(ring);
    NEAR(std::hypot(rp[0].localPos.x,rp[0].localPos.y),0.3,1e-9,"ring radius"); }

  // ---- parametric assets + LOD + export
  { auto cat=assetCatalog();
    CHECK(cat.size()==11,"asset catalog kinds");
    for(auto& e:cat){
      CHECK(e.trianglesHigh>e.trianglesLow,"LOD high > low triangles");
      CHECK(e.trianglesLow>0,"LOD low nonempty");
    }
    auto spot=generateAsset(defaultAssetParams(AssetKind::Spot),Lod::High);
    CHECK(spot.pivots.count("pan")&&spot.pivots.count("tilt")&&spot.pivots.count("lens"),
          "moving head pivots");
    CHECK(spot.bounds.valid&&spot.bounds.size().y>0.5,"spot bounds height");
    bool lensEmissive=false; for(auto& part:spot.parts) if(part.name=="lens") lensEmissive=part.emissive;
    CHECK(lensEmissive,"lens emissive part");
    // pan pose rotates lens position
    auto p0=defaultAssetParams(AssetKind::Beam);
    auto p90=p0; p90.panDeg=90;
    auto m0=generateAsset(p0,Lod::Low), m90=generateAsset(p90,Lod::Low);
    CHECK(std::abs(m0.pivots["lens"].z)>std::abs(m0.pivots["lens"].x),"lens faces +z at pan0");
    CHECK(std::abs(m90.pivots["lens"].x)>std::abs(m90.pivots["lens"].z),"lens faces sideways pan90");
    auto bar=generateAsset(defaultAssetParams(AssetKind::Bar),Lod::Medium);
    int lenses=0; for(auto& part:bar.parts) if(part.name=="lens")++lenses;
    CHECK(lenses==10,"bar 10 lens cells");
    std::string obj=exportObj(spot,"spot");
    CHECK(contains(obj,"o spot")&&contains(obj,"g lens")&&contains(obj,"\nf "),"OBJ export");
    std::string gltf=exportGltfJson(spot,"spot");
    CHECK(contains(gltf,"\"asset\":{\"version\":\"2.0\""),"glTF version");
    CHECK(contains(gltf,"data:application/octet-stream;base64,"),"glTF embedded buffer");
    CHECK(contains(gltf,"\"pivots\"")&&contains(gltf,"\"tilt\""),"glTF pivots extras");
    CHECK(base64Encode({'M','a','n'})=="TWFu","base64 known vector");
    CHECK(base64Encode({'M'})=="TQ==","base64 padding"); }

  // ---- smart matching integration
  { CHECK(classifyAssetText("Moving Head Beam",1,3)==AssetKind::Beam,"classify beam");
    CHECK(classifyAssetText("LED Bar",10,0)==AssetKind::Bar,"classify bar");
    CHECK(classifyAssetText("Blinder",4,0)==AssetKind::Blinder,"classify blinder");
    CHECK(classifyAssetText("Moving Head",1,40)==AssetKind::Wash,"classify wash by angle");
    CHECK(classifyAssetText("Mystery",0,0)==AssetKind::Generic,"classify unknown generic");
    lumen::fixtures::FixtureDefinition def;
    def.manufacturer="Generic"; def.model="Beam 230";
    def.categories={"Moving Head","Beam"};
    def.physical.dimensionsMm=std::array<double,3>{340,600,380};
    def.optics.beamAngleMinDeg=3;
    auto params=assetParamsFor(def);
    CHECK(params.kind==AssetKind::Beam,"params kind from definition");
    NEAR(params.widthM,0.34,1e-9,"dims mm->m");
    lumen::fixtures::MatchResult match;
    match.kind=lumen::fixtures::MatchKind::Similar;
    match.isApproximate=true; match.approximation="similar model, declared";
    match.generated=def;
    auto matched=assetForMatch(match,Lod::Medium);
    CHECK(matched.isApproximate&&contains(matched.approximation,"declared"),
          "approximate flag passthrough");
    CHECK(matched.mesh.triangleCount()>0,"matched asset mesh");
    CHECK(matched.matchKind=="Similar"||matched.matchKind=="similar"||!matched.matchKind.empty(),
          "match kind recorded");
    lumen::fixtures::MatchResult none;
    auto fallback=assetForMatch(none,Lod::Low);
    CHECK(fallback.params.kind==AssetKind::Generic&&fallback.isApproximate,
          "no-match generic labelled approximate"); }

  std::printf("stage2: %d checks, %d failures\n",checks,fails);
  return fails?1:0;
}

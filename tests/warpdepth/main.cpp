// S20.04 warpdepth tests: projection mapping registry + real
// lumen::warp geometry probe (corner-pin homography residuals,
// mesh round-trip, edge-blend feather, mask alpha, sample
// coverage/overlap, CPU raster checksum). No projector/display/
// GPU/output, TX OFF, stage intent only, output never inferred.
#include "lumen/warpdepth/warpdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::warpdepth;
static int g_pass=0,g_fail=0;
#define CHECK(c) do{ if(c)g_pass++; else {g_fail++; std::printf("FAIL %d: %s\n",__LINE__,#c);} }while(0)
static double bench_ms(const char* name,int n,auto&& fn){
  double best=1e18;
  for(int rep=0;rep<3;rep++){auto t0=std::chrono::steady_clock::now();fn();
    double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count();
    if(ms<best)best=ms;}
  std::printf("bench N=%d %s %.2f ms/op\n",n,name,best);
  return best;
}
int main(int argc,char** argv){
  bool bench=argc>1&&std::strcmp(argv[1],"--bench")==0;
  std::string err;
  // --- generation IT/EN deterministic ---
  auto g1=generate("concerto tour corner pin angoli completo, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.policy=="corner-pin");
  CHECK(g1.scope=="full");CHECK(g1.surfaces==8);CHECK(g1.projectors==2);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club mesh griglia rapido","club");
  CHECK(g2.policy=="mesh");CHECK(g2.surfaces==2);CHECK(g2.probe_steps==4);CHECK(validate(g2));
  auto g3=generate("spettacolo teatrale geometria preciso accurato","theatre");
  CHECK(g3.scope=="geometry");
  CHECK(g3.coverage_target_pct==90);CHECK(g3.distortion_tolerance_pct==10);
  CHECK(validate(g3));
  auto g4=generate("broadcast studio manuale misto automatico","broadcast");
  CHECK(g4.policy=="manual");CHECK(g4.scope=="mixed");CHECK(validate(g4));
  auto g5=generate("accendi il proiettore fisico output fisico","custom");
  CHECK(g5.output_enabled==0);CHECK(g5.policy=="manual");
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("mesh senza mesh 8 superfici 12 passi 3 proiettori","custom");
  CHECK(g6.policy=="corner-pin");CHECK(g6.allow_mesh==0);
  CHECK(g6.surfaces==8);CHECK(g6.probe_steps==12);CHECK(g6.projectors==3);CHECK(validate(g6));
  auto g7=generate("edge blend fusione maschera","custom");
  CHECK(g7.policy=="blend");CHECK(g7.scope=="blend");CHECK(validate(g7));
  // --- real lumen::warp geometry probe metrics ---
  auto m1=warp_metrics(g1);
  CHECK(m1.samples_total==64);CHECK(m1.surfaces_used==8);
  CHECK(m1.covered_samples==64);CHECK(m1.mapped_surfaces==8);
  CHECK(m1.overlap_samples==56);CHECK(m1.residual_x1000==0);CHECK(m1.mask_count==8);
  CHECK(m1.uncovered_pct==0);CHECK(m1.valid_surfaces==8);CHECK(m1.invalid_surfaces==0);
  CHECK(m1.blend_edges==14);CHECK(m1.area_pct==23);CHECK(m1.blend_sum_pct==100);
  CHECK(m1.mesh_surfaces==0);CHECK(m1.projectors_seen==2);
  CHECK(m1.warp_ok);CHECK(m1.coverage_pct==100);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.mapping_name=="corner-pin");
  auto m3=warp_metrics(g3);
  CHECK(m3.surfaces_used==4);CHECK(m3.covered_samples==64);CHECK(m3.mapped_surfaces==4);
  CHECK(m3.overlap_samples==48);CHECK(m3.mesh_surfaces==4);CHECK(m3.coverage_pct==100);
  CHECK(m3.warp_ok);CHECK(m3.valid_surfaces==4);CHECK(m3.mask_count==0);
  auto m4=warp_metrics(g4);
  CHECK(m4.covered_samples==64);CHECK(m4.uncovered_pct==0);CHECK(m4.overlap_samples==48);
  CHECK(m4.coverage_pct==100);CHECK(m4.mesh_surfaces==4);CHECK(m4.blend_sum_pct==100);
  auto m2=warp_metrics(g2);
  CHECK(m2.surfaces_used==2);CHECK(m2.covered_samples==16);CHECK(m2.overlap_samples==8);
  CHECK(m2.mesh_surfaces==2);CHECK(m2.mesh_points==32);
  Profile noProj=g1;noProj.projectors=0;
  CHECK(warp_metrics(noProj).violations.find("no-projector")!=std::string::npos);
  CHECK(!warp_metrics(noProj).within_budget);CHECK(warp_metrics(noProj).mapped_surfaces==0);
  Profile oneProj=g7;oneProj.projectors=1;
  CHECK(warp_metrics(oneProj).violations.find("single-projector-no-blend")!=std::string::npos);
  CHECK(warp_metrics(oneProj).blend_sum_pct==0);
  Profile noMesh=g2;noMesh.allow_mesh=0;
  CHECK(warp_metrics(noMesh).mesh_surfaces==0);
  CHECK(warp_metrics(noMesh).violations.find("mesh-not-observed")!=std::string::npos);
  Profile tiny=g1;tiny.overlap_budget=1;
  CHECK(warp_metrics(tiny).violations.find("overlap-over-budget")!=std::string::npos);
  Profile zeroB=g1;zeroB.overlap_budget=0;
  CHECK(warp_metrics(zeroB).violations.find("overlap-budget-zero")!=std::string::npos);
  Profile win=g2;win.mesh_window=2;
  CHECK(!warp_metrics(win).warp_ok);
  CHECK(warp_metrics(win).violations.find("mesh-window-over")!=std::string::npos);
  // determinism + mesh vs corner-pin checksum differ (geometry really runs)
  CHECK(warp_metrics(g1).checksum==m1.checksum);
  Profile meshVar=g1;meshVar.policy="mesh";
  CHECK(warp_metrics(meshVar).checksum!=m1.checksum);
  CHECK(warp_metrics(meshVar).mesh_surfaces==8);
  Profile blendVar=g1;blendVar.scope="blend";
  CHECK(warp_metrics(blendVar).covered_samples==64);
  CHECK(warp_metrics(blendVar).mesh_surfaces==0);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.policy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.surfaces=17;CHECK(!validate(bad,&err));
  bad=g1;bad.projectors=9;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_steps=33;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("warp-concert-corner-pin")!=nullptr);
  CHECK(r.find("warp-theatre-geometry")->locked);
  CHECK(stats(*r.find("warp-concert-corner-pin")).stageable);
  CHECK(stats(*r.find("warp-broadcast-manual")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="warp-test";q.name="Test Warp";
  CHECK(r.upsert(q,&err));CHECK(r.find("warp-test")!=nullptr);
  CHECK(r.duplicate("warp-test","warp-test2",&err));
  CHECK(!r.duplicate("warp-test","warp-test2",&err));
  CHECK(r.rename("warp-test2","Rinominato",&err));
  CHECK(r.move("warp-test2",-1,&err));
  CHECK(r.set_favorite("warp-test2",true,&err));
  CHECK(r.set_note("warp-test2","nota",&err));
  CHECK(r.set_locked("warp-test2",true,&err));
  CHECK(!r.remove("warp-test2",&err));
  CHECK(!r.rename("warp-test2","X",&err));
  Profile lockedEdit=*r.find("warp-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("warp-test2",false,&err));
  CHECK(r.remove("warp-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"warp-concert-corner-pin","warp-theatre-geometry","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"warp-concert-corner-pin"},"surfaces","",2);
  CHECK(br.changed==1);CHECK(r.find("warp-concert-corner-pin")->surfaces==10);
  br=r.batch({"warp-concert-corner-pin"},"surfaces","",99);
  CHECK(r.find("warp-concert-corner-pin")->surfaces==16);  // clamped
  br=r.batch({"warp-concert-corner-pin"},"policy","mesh",0);
  CHECK(br.changed==1);CHECK(r.find("warp-concert-corner-pin")->policy=="mesh");
  br=r.batch({"warp-concert-corner-pin"},"policy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"warp-concert-corner-pin"},"auto-blend","",0);
  CHECK(r.find("warp-concert-corner-pin")->auto_blend==0);
  br=r.batch({"warp-concert-corner-pin"},"allow-mesh","",0);
  CHECK(r.find("warp-concert-corner-pin")->allow_mesh==0);
  for(const char* op:{"coverage-target","distortion-tolerance","history-depth",
      "confidence-floor","projectors","probe-steps","render-budget",
      "overlap-budget","feather","mask-steps","mesh-window","confidence",
      "mask-cap-pct","settle","sample","min-headroom","uncovered-cap"})
    CHECK(r.batch({"warp-test"},op,"",1).changed<=1);
  br=r.batch({"warp-test"},"scope","mixed",0);
  CHECK(r.find("warp-test")->scope=="mixed");
  br=r.batch({"warp-test"},"purpose","club",0);
  CHECK(r.find("warp-test")->purpose=="club");
  br=r.batch({"warp-test"},"prefix-name","[T] ",0);
  CHECK(r.find("warp-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"warp-test"},"remove-tag","concert",0);
  CHECK(br.changed==1);
  // search/filter/sort
  CHECK(!r.search("concert",0,false,"",false,false).empty());
  CHECK(r.search("zzz-no-match",0,false,"",false,false).empty());
  CHECK(!r.search("",6,true,"",false,false).empty());
  CHECK(!r.search("",0,false,"",true,false).empty());
  CHECK(!r.search("",0,false,"",false,true).empty());
  // diagnostics + report formats
  Profile diag=g1;diag.id="warp-diag";diag.name="Diag";diag.projectors=0;
  diag.description="";diag.tags={};diag.confidence_pct=10;
  CHECK(r.upsert(diag,&err));
  CHECK(!r.diagnostics().empty());
  CHECK(r.remove("warp-diag",&err));
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,purpose,policy,scope")!=std::string::npos);
  CHECK(r.report(2).find("S20.04")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-WARPDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-WARPDEPTH-1\nP|warp-v1|V1|concert|corner-pin|full|4|80|18|4|35|2\nEND\n",&err));
  CHECK(r3.find("warp-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_policy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_policy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="warp-theatre-geometry";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_policy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("warp-theatre-geometry")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("warp-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","warp-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","warp-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));
  CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","mesh griglia",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("coverage")!=std::string::npos);
  CHECK(r.preview(*prop).find("validSurfaces")!=std::string::npos);
  CHECK(r.explain(*prop).find("virtuale")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","mesh griglia",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.coverage_target_pct>prop->profile.coverage_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("warp-concert-corner-pin",&err));
  CHECK(fresh.staged_intent().find("intent:warp:")!=std::string::npos);
  fresh.batch({"warp-concert-corner-pin"},"projectors","",-99);
  CHECK(!fresh.stage_intent("warp-concert-corner-pin",&err));
  CHECK(!fresh.stage_intent("ghost",&err));
  CHECK(!fresh.request_output(true,&err));
  CHECK(fresh.request_output(false,&err));
  // state json
  std::string js=fresh.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"policy\"")!=std::string::npos);
  CHECK(js.find("\"coveragePct\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("concerto tour corner pin completo chiedimi","concert");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="warp-"+std::to_string(i);qq.name="Warp "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","mesh griglia",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club mesh griglia","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("warp-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"probe-steps","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("warpdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

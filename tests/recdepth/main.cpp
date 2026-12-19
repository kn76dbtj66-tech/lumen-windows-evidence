// S17.07 recdepth tests: metric reconstruction registry + real
// lumen::stagecapture project/ray/triangulate/estimateScale/
// reconstruct probe (deterministic synthetic annotated points
// with known truth, RMS error measured vs truth, outlier share,
// single-camera/parallel-ray/scale-anchor refusals). No camera/
// image/CV real, never rigging data, profile never applied,
// TX OFF, stage intent only, output never inferred.
#include "lumen/recdepth/recdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::recdepth;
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
  // --- generation IT/EN deterministic, tighten-only ---
  auto g1=generate("teatro theatre arco arc segmento preciso conferma","theatre");
  CHECK(g1.mode=="theatre");CHECK(g1.layout=="arc");
  CHECK(g1.reference=="segment");CHECK(g1.outlier_cap_x10==0);
  CHECK(g1.cameras==4);CHECK(g1.baseline_x10==80);CHECK(g1.error_cap_mm==100);
  CHECK(g1.noise_px_x10==5);CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("arena orbita orbit multi lontano festival","arena");
  CHECK(g2.mode=="arena");CHECK(g2.layout=="orbit");CHECK(g2.reference=="multi");
  CHECK(g2.probe_points==36);CHECK(g2.cameras==6);CHECK(g2.distance_x10==220);
  CHECK(validate(g2));
  auto g3=generate("studio griglia grid altezza preciso vicino","studio");
  CHECK(g3.layout=="grid");CHECK(g3.reference=="height");
  CHECK(g3.distance_x10==90);CHECK(g3.error_cap_mm==100);CHECK(validate(g3));
  auto g4=generate("club linea line singolo","club");
  CHECK(g4.mode=="club");CHECK(g4.layout=="line");CHECK(g4.reference=="single");
  CHECK(g4.cameras==3);CHECK(validate(g4));
  auto g5=generate("accendi output fisico","custom");
  CHECK(g5.output_enabled==0);CHECK(g5.allow_export==0);
  CHECK(g5.scale_required==1);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("concerto 36 punti 6 camere, baseline:12; distanza:20","concert");
  CHECK(g6.probe_points==36);CHECK(g6.cameras==6);
  CHECK(g6.baseline_x10==120);CHECK(g6.distance_x10==200);CHECK(validate(g6));
  auto g7=generate("esterno outdoor senza export","outdoor");
  CHECK(g7.mode=="outdoor");CHECK(g7.allow_export==0);
  CHECK(g7.scale_required==1);CHECK(validate(g7));
  auto g8=generate("broadcast tv preciso","broadcast");
  CHECK(g8.mode=="broadcast");CHECK(g8.resolved_target_pct==90);
  CHECK(g8.noise_px_x10==5);CHECK(validate(g8));
  // --- real stagecapture triangulation probe metrics ---
  auto m1=rec_metrics(g1);
  CHECK(m1.points_used==24);CHECK(m1.untested_pct==0);
  CHECK(m1.error_breach_mm==0);CHECK(m1.probe_errors==0);
  CHECK(m1.points_checked==24);CHECK(m1.eval_total==24);
  CHECK(m1.resolved_clean+m1.unresolved_count==24);
  CHECK(m1.recon_ok);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.layout_name=="arc");
  CHECK(m1.reference_kind=="segment");
  CHECK(m1.ops_generated>0);CHECK(m1.points_total==24);
  CHECK(m1.resolved_pct>=g1.resolved_target_pct);
  CHECK(m1.rec_checks>=8);CHECK(m1.cameras_seen==4);
  CHECK(m1.rms_error_mm<=g1.error_cap_mm);CHECK(m1.rms_error_mm>=0);
  CHECK(m1.mean_confidence_pct>0);CHECK(m1.annotations_checked>=48);
  CHECK(m1.session_total==12);CHECK(m1.session_resolved>0);
  CHECK(m1.scale_error_pct_x10<100);  // scale anchor within 10%
  auto m3=rec_metrics(g3);
  CHECK(m3.recon_ok);CHECK(m3.probe_errors==0);CHECK(m3.resolved_pct>=80);
  auto m4=rec_metrics(g4);
  CHECK(m4.probe_errors==0);CHECK(m4.cameras_seen==3);CHECK(m4.rec_checks>=8);
  auto m2=rec_metrics(g2);
  CHECK(m2.probe_errors==0);CHECK(m2.cameras_seen==6);
  CHECK(m2.eval_checks>m2.eval_total);CHECK(m2.session_resolved>0);
  Profile noBase=g1;noBase.baseline_x10=0;
  CHECK(rec_metrics(noBase).violations.find("baseline-too-narrow")!=std::string::npos);
  CHECK(!rec_metrics(noBase).within_budget);
  Profile noRef=g1;noRef.references=0;
  CHECK(!rec_metrics(noRef).recon_ok);
  CHECK(rec_metrics(noRef).violations.find("scale-anchor-missing")!=std::string::npos);
  Profile tiny=g1;tiny.ops_budget=0;
  CHECK(rec_metrics(tiny).violations.find("ops-budget-zero")!=std::string::npos);
  Profile oneCam=g1;oneCam.cameras=1;
  CHECK(rec_metrics(oneCam).resolved_pct==0);
  CHECK(!rec_metrics(oneCam).within_budget);
  CHECK(rec_metrics(oneCam).violations.find("single-camera")!=std::string::npos);
  CHECK(rec_metrics(oneCam).violations.find("resolved-below-target")!=std::string::npos);
  Profile noisy=g1;noisy.noise_px_x10=40;noisy.error_cap_mm=10;
  CHECK(rec_metrics(noisy).rms_error_mm>m1.rms_error_mm);  // noise really hurts
  Profile outl=g1;outl.outlier_cap_x10=30;
  CHECK(rec_metrics(outl).rms_error_mm>m1.rms_error_mm);  // outliers really hurt
  Profile sampled=g1;sampled.sample_pct=50;
  CHECK(rec_metrics(sampled).sampled_points==12);
  CHECK(rec_metrics(sampled).untested_pct==50);
  // determinism + variant checksum differs (probe really runs)
  CHECK(rec_metrics(g1).checksum==m1.checksum);
  Profile var=g1;var.outlier_cap_x10=20;
  CHECK(rec_metrics(var).checksum!=m1.checksum);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.layout="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.reference="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.mode="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_points=65;CHECK(!validate(bad,&err));
  bad=g1;bad.baseline_x10=181;CHECK(!validate(bad,&err));
  bad=g1;bad.outlier_cap_x10=31;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.noise_px_x10=41;CHECK(!validate(bad,&err));
  bad=g1;bad.error_cap_mm=5;CHECK(!validate(bad,&err));
  bad=g1;bad.cameras=10;CHECK(!validate(bad,&err));
  bad=g1;bad.distance_x10=301;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("rec-theatre-arc")!=nullptr);
  CHECK(r.find("rec-concert-line")->locked);
  CHECK(stats(*r.find("rec-theatre-arc")).stageable);
  CHECK(stats(*r.find("rec-studio-grid")).valid);
  CHECK(stats(*r.find("rec-concert-line")).valid);
  // CRUD + locked
  Profile q=g1;q.id="rec-test";q.name="Test Reconstruction";
  CHECK(r.upsert(q,&err));CHECK(r.find("rec-test")!=nullptr);
  CHECK(r.duplicate("rec-test","rec-test2",&err));
  CHECK(!r.duplicate("rec-test","rec-test2",&err));
  CHECK(r.rename("rec-test2","Rinominato",&err));
  CHECK(r.move("rec-test2",-1,&err));
  CHECK(r.set_favorite("rec-test2",true,&err));
  CHECK(r.set_note("rec-test2","nota",&err));
  CHECK(r.set_locked("rec-test2",true,&err));
  CHECK(!r.remove("rec-test2",&err));
  CHECK(!r.rename("rec-test2","X",&err));
  Profile lockedEdit=*r.find("rec-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("rec-test2",false,&err));
  CHECK(r.remove("rec-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"rec-theatre-arc","rec-concert-line","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"rec-theatre-arc"},"probe-points","",2);
  CHECK(br.changed==1);CHECK(r.find("rec-theatre-arc")->probe_points==26);
  br=r.batch({"rec-theatre-arc"},"probe-points","",999);
  CHECK(r.find("rec-theatre-arc")->probe_points==64);  // clamped
  br=r.batch({"rec-theatre-arc"},"layout","orbit",0);
  CHECK(br.changed==1);CHECK(r.find("rec-theatre-arc")->layout=="orbit");
  br=r.batch({"rec-theatre-arc"},"layout","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"rec-theatre-arc"},"scale-required","",1);
  CHECK(r.find("rec-theatre-arc")->scale_required==1);
  br=r.batch({"rec-theatre-arc"},"allow-export","",0);
  CHECK(r.find("rec-theatre-arc")->allow_export==0);
  br=r.batch({"rec-theatre-arc"},"outlier-cap","",999);
  CHECK(r.find("rec-theatre-arc")->outlier_cap_x10==30);  // clamped outlier share
  for(const char* op:{"resolved-target","residual-tolerance","cameras",
      "confidence-floor","baseline","noise","probe-budget",
      "ops-budget","error-cap","references","confidence",
      "unresolved-cap-pct","distance","sample","min-headroom","untested-cap"})
    CHECK(r.batch({"rec-test"},op,"",1).changed<=1);
  br=r.batch({"rec-test"},"reference","height",0);
  CHECK(r.find("rec-test")->reference=="height");
  br=r.batch({"rec-test"},"mode","arena",0);
  CHECK(r.find("rec-test")->mode=="arena");
  br=r.batch({"rec-test"},"prefix-name","[T] ",0);
  CHECK(r.find("rec-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"rec-test"},"remove-tag","theatre",0);
  CHECK(br.changed==1);
  // search/filter/sort
  CHECK(!r.search("theatre",0,false,"",false,false).empty());
  CHECK(r.search("zzz-no-match",0,false,"",false,false).empty());
  CHECK(!r.search("",6,true,"",false,false).empty());
  CHECK(!r.search("",0,false,"",true,false).empty());
  CHECK(!r.search("",0,false,"",false,true).empty());
  // diagnostics + report formats
  Profile diag=g1;diag.id="rec-diag";diag.name="Diag";diag.baseline_x10=0;
  diag.description="";diag.tags={};diag.confidence_pct=10;diag.references=0;
  CHECK(r.upsert(diag,&err));
  CHECK(!r.diagnostics().empty());
  CHECK(r.remove("rec-diag",&err));
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,mode,layout,reference")!=std::string::npos);
  CHECK(r.report(2).find("S17.07")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-RECDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  CHECK(enc.find("intentOnly=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  CHECK(!r.decode("LUMEN-RECDEPTH-2\ntxOff=1\nP|short\nEND\n",&err));
  CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-RECDEPTH-1\nP|rec-v1|V1|theatre|arc|segment|24|80|50|4|35|80\nEND\n",&err));
  CHECK(r3.find("rec-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_strategy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_strategy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="rec-concert-line";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_strategy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("rec-concert-line")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("rec-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","rec-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","rec-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("rec","theatre",&err));
  CHECK(r.saved_search("rec").value()=="theatre");
  CHECK(r.delete_saved_search("rec"));
  CHECK(!r.saved_search("rec").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("arena","orbita multi lontano",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(prop->profile.outlier_cap_x10<=30);
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("resolved")!=std::string::npos);
  CHECK(r.preview(*prop).find("resolvedClean")!=std::string::npos);
  CHECK(r.explain(*prop).find("stagecapture")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("arena","orbita multi lontano",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.reference!=prop->profile.reference||
        prop2->profile.resolved_target_pct>prop->profile.resolved_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("rec-theatre-arc",&err));
  CHECK(fresh.staged_intent().find("intent:rec:")!=std::string::npos);
  fresh.batch({"rec-theatre-arc"},"baseline","",-999);
  CHECK(!fresh.stage_intent("rec-theatre-arc",&err));
  CHECK(!fresh.stage_intent("ghost",&err));
  CHECK(!fresh.request_output(true,&err));
  CHECK(fresh.request_output(false,&err));
  // state json
  std::string js=fresh.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"layout\"")!=std::string::npos);
  CHECK(js.find("\"resolvedPct\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    { // perf budget: reconstruction of 500 annotated points <= 100 ms
      Profile bp=g1;bp.probe_points=64;int k=0;
      double ms=bench_ms("triangulate500pts",500,[&]{
        for(int i=0;i<8;i++){Profile v=bp;v.noise_px_x10=5+(k++%20);
          volatile int r=rec_metrics(v).rms_error_mm;(void)r;}});
      std::printf("perf budget 500 points <=100ms: %.2f ms %s\n",ms,ms<=100?"PASS":"FAIL");
      CHECK(ms<=100); }
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("teatro arco segmento preciso conferma","theatre");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="rec-"+std::to_string(i);qq.name="Reconstruction "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("theatre",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("arena","orbita multi lontano",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("arena orbita multi lontano","arena").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("rec-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"noise","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("recdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

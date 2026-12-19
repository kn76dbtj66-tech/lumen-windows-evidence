// S17.02 modeldepth tests: fixture 3D model library registry +
// real lumen::fixmodel probe (procedural families, high/low LOD,
// decimation, validation, alias resolution, JSON round-trip,
// model hash). No GLB/vendor/GPU/output, TX OFF, stage intent
// only, output never inferred.
#include "lumen/modeldepth/modeldepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::modeldepth;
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
  auto g1=generate("concerto tour alta definizione completo, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.policy=="high-lod");
  CHECK(g1.scope=="full");CHECK(g1.families==8);CHECK(g1.variants==2);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club leggero rapido","club");
  CHECK(g2.policy=="low-lod");CHECK(g2.families==4);CHECK(g2.probe_steps==4);CHECK(validate(g2));
  auto g3=generate("spettacolo teatrale geometria preciso accurato","theatre");
  CHECK(g3.scope=="geometry");
  CHECK(g3.valid_target_pct==90);CHECK(g3.face_loss_tolerance_pct==35);CHECK(g3.cell_mm==25);
  CHECK(validate(g3));
  auto g4=generate("broadcast studio manuale misto automatico","broadcast");
  CHECK(g4.policy=="manual");CHECK(g4.scope=="mixed");CHECK(validate(g4));
  auto g5=generate("accendi output fisico","custom");
  CHECK(g5.output_enabled==0);CHECK(g5.policy=="manual");
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("decimazione senza decimazione 8 famiglie 12 passi 3 varianti","custom");
  CHECK(g6.policy=="high-lod");CHECK(g6.allow_decimation==0);
  CHECK(g6.families==8);CHECK(g6.probe_steps==12);CHECK(g6.variants==3);CHECK(validate(g6));
  auto g7=generate("parti modelli","custom");
  CHECK(g7.policy=="high-lod");CHECK(g7.scope=="parts");CHECK(validate(g7));
  // --- real lumen::fixmodel catalog probe metrics ---
  auto m1=model_metrics(g1);
  CHECK(m1.samples_total==16);CHECK(m1.families_used==8);
  CHECK(m1.valid_samples==16);CHECK(m1.models_generated==16);
  CHECK(m1.decimated_models==0);CHECK(m1.roundtrip_error_x1000==0);CHECK(m1.alias_resolved==8);
  CHECK(m1.uncovered_pct==0);CHECK(m1.valid_models==16);CHECK(m1.invalid_models==0);
  CHECK(m1.parts_total==30);CHECK(m1.face_retention_pct==100);CHECK(m1.lod_retention_pct==36);CHECK(m1.vertices_max==502);
  CHECK(m1.decimated_families==0);CHECK(m1.variants_seen==2);
  CHECK(m1.model_ok);CHECK(m1.valid_pct==100);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.policy_name=="high-lod");
  auto m3=model_metrics(g3);
  CHECK(m3.families_used==4);CHECK(m3.valid_samples==8);CHECK(m3.models_generated==8);
  CHECK(m3.decimated_models==0);CHECK(m3.decimated_families==0);CHECK(m3.valid_pct==100);
  CHECK(m3.model_ok);CHECK(m3.valid_models==8);CHECK(m3.alias_resolved==4);CHECK(m3.parts_total==0);
  auto m4=model_metrics(g4);
  CHECK(m4.valid_samples==8);CHECK(m4.uncovered_pct==0);CHECK(m4.decimated_models==0);
  CHECK(m4.valid_pct==100);CHECK(m4.decimated_families==0);CHECK(m4.lod_retention_pct==34);CHECK(m4.parts_total==19);
  auto m2=model_metrics(g2);
  CHECK(m2.families_used==4);CHECK(m2.valid_samples==8);CHECK(m2.decimated_models==0);
  CHECK(m2.decimated_families==0);CHECK(m2.vertices_max==502);CHECK(m2.alias_resolved==4);
  Profile noVar=g1;noVar.variants=0;
  CHECK(model_metrics(noVar).violations.find("no-variant")!=std::string::npos);
  CHECK(!model_metrics(noVar).within_budget);CHECK(model_metrics(noVar).models_generated==0);
  Profile oneVar=g2;oneVar.variants=1;
  CHECK(model_metrics(oneVar).violations.find("single-variant-low-lod")!=std::string::npos);
  CHECK(model_metrics(oneVar).models_generated==4);
  Profile noDec=generate("concerto decimazione completo","concert");noDec.allow_decimation=0;
  CHECK(model_metrics(noDec).decimated_families==0);
  CHECK(model_metrics(noDec).violations.find("decimation-not-observed")!=std::string::npos);
  Profile tiny=generate("concerto decimazione completo","concert");tiny.decimation_budget=1;
  CHECK(model_metrics(tiny).violations.find("decimation-over-budget")!=std::string::npos);
  Profile zeroB=tiny;zeroB.decimation_budget=0;
  CHECK(model_metrics(zeroB).violations.find("decimation-budget-zero")!=std::string::npos);
  Profile win=g2;win.vertex_window=128;
  CHECK(!model_metrics(win).model_ok);
  CHECK(model_metrics(win).violations.find("vertex-window-over")!=std::string::npos);
  // determinism + decimated vs high-lod checksum differ (probe really runs)
  auto mDec=model_metrics(generate("concerto decimazione completo","concert"));
  CHECK(mDec.decimated_families==4);CHECK(mDec.decimated_models==8);
  CHECK(mDec.face_retention_pct==42);CHECK(mDec.within_budget);
  CHECK(model_metrics(g1).checksum==m1.checksum);
  Profile decVar=g1;decVar.policy="decimated";decVar.variants=4;
  CHECK(model_metrics(decVar).checksum!=m1.checksum);
  CHECK(model_metrics(decVar).decimated_families==8);
  Profile partsVar=g1;partsVar.scope="parts";
  CHECK(model_metrics(partsVar).valid_samples==16);
  CHECK(model_metrics(partsVar).decimated_families==0);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.policy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.families=17;CHECK(!validate(bad,&err));
  bad=g1;bad.variants=9;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_steps=33;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("model-concert-high-lod")!=nullptr);
  CHECK(r.find("model-theatre-geometry")->locked);
  CHECK(stats(*r.find("model-concert-high-lod")).stageable);
  CHECK(stats(*r.find("model-broadcast-manual")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="model-test";q.name="Test Model";
  CHECK(r.upsert(q,&err));CHECK(r.find("model-test")!=nullptr);
  CHECK(r.duplicate("model-test","model-test2",&err));
  CHECK(!r.duplicate("model-test","model-test2",&err));
  CHECK(r.rename("model-test2","Rinominato",&err));
  CHECK(r.move("model-test2",-1,&err));
  CHECK(r.set_favorite("model-test2",true,&err));
  CHECK(r.set_note("model-test2","nota",&err));
  CHECK(r.set_locked("model-test2",true,&err));
  CHECK(!r.remove("model-test2",&err));
  CHECK(!r.rename("model-test2","X",&err));
  Profile lockedEdit=*r.find("model-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("model-test2",false,&err));
  CHECK(r.remove("model-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"model-concert-high-lod","model-theatre-geometry","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"model-concert-high-lod"},"families","",2);
  CHECK(br.changed==1);CHECK(r.find("model-concert-high-lod")->families==10);
  br=r.batch({"model-concert-high-lod"},"families","",99);
  CHECK(r.find("model-concert-high-lod")->families==16);  // clamped
  br=r.batch({"model-concert-high-lod"},"policy","decimated",0);
  CHECK(br.changed==1);CHECK(r.find("model-concert-high-lod")->policy=="decimated");
  br=r.batch({"model-concert-high-lod"},"policy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"model-concert-high-lod"},"auto-lod","",0);
  CHECK(r.find("model-concert-high-lod")->auto_lod==0);
  br=r.batch({"model-concert-high-lod"},"allow-decimation","",0);
  CHECK(r.find("model-concert-high-lod")->allow_decimation==0);
  for(const char* op:{"valid-target","face-loss-tolerance","history-depth",
      "confidence-floor","variants","probe-steps","probe-budget",
      "decimation-budget","cell","alias-steps","vertex-window","confidence",
      "invalid-cap-pct","reload","sample","min-headroom","uncovered-cap"})
    CHECK(r.batch({"model-test"},op,"",1).changed<=1);
  br=r.batch({"model-test"},"scope","mixed",0);
  CHECK(r.find("model-test")->scope=="mixed");
  br=r.batch({"model-test"},"purpose","club",0);
  CHECK(r.find("model-test")->purpose=="club");
  br=r.batch({"model-test"},"prefix-name","[T] ",0);
  CHECK(r.find("model-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"model-test"},"remove-tag","concert",0);
  CHECK(br.changed==1);
  // search/filter/sort
  CHECK(!r.search("concert",0,false,"",false,false).empty());
  CHECK(r.search("zzz-no-match",0,false,"",false,false).empty());
  CHECK(!r.search("",6,true,"",false,false).empty());
  CHECK(!r.search("",0,false,"",true,false).empty());
  CHECK(!r.search("",0,false,"",false,true).empty());
  // diagnostics + report formats
  Profile diag=g1;diag.id="model-diag";diag.name="Diag";diag.variants=0;
  diag.description="";diag.tags={};diag.confidence_pct=10;
  CHECK(r.upsert(diag,&err));
  CHECK(!r.diagnostics().empty());
  CHECK(r.remove("model-diag",&err));
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,purpose,policy,scope")!=std::string::npos);
  CHECK(r.report(2).find("S17.02")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-MODELDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-MODELDEPTH-1\nP|model-v1|V1|concert|high-lod|full|4|80|60|4|35|2\nEND\n",&err));
  CHECK(r3.find("model-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_policy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_policy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="model-theatre-geometry";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_policy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("model-theatre-geometry")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("model-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","model-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","model-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));
  CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","leggero rapido",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("valid")!=std::string::npos);
  CHECK(r.preview(*prop).find("validModels")!=std::string::npos);
  CHECK(r.explain(*prop).find("fixmodel")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","leggero rapido",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.valid_target_pct>prop->profile.valid_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("model-concert-high-lod",&err));
  CHECK(fresh.staged_intent().find("intent:model:")!=std::string::npos);
  fresh.batch({"model-concert-high-lod"},"variants","",-99);
  CHECK(!fresh.stage_intent("model-concert-high-lod",&err));
  CHECK(!fresh.stage_intent("ghost",&err));
  CHECK(!fresh.request_output(true,&err));
  CHECK(fresh.request_output(false,&err));
  // state json
  std::string js=fresh.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"policy\"")!=std::string::npos);
  CHECK(js.find("\"validPct\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("concerto tour alta definizione completo chiedimi","concert");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="model-"+std::to_string(i);qq.name="Model "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","leggero rapido",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club leggero rapido","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("model-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"probe-steps","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("modeldepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

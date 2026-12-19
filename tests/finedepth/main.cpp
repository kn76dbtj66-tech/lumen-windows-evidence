// S28.06 finedepth tests: on-device fine-tuning registry +
// real lumen::teach2 OnlineLearner/ContextualAdapters/quality probe
// (labelled synthetic preference examples, held-out accuracy, drift
// guard, frozen/invalid refusal, snapshot restore). No real operator
// data, no neural fine-tune/LM, weights never applied, TX OFF,
// stage intent only, output never inferred.
#include "lumen/finedepth/finedepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::finedepth;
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
  auto g1=generate("online sgd completo tour, chiedimi prima","online");
  CHECK(g1.mode=="online");CHECK(g1.strategy=="sgd");
  CHECK(g1.scope=="full");CHECK(g1.examples==360);CHECK(g1.adapters==6);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("contestuale sezioni shrinkage adapter sezione","contextual");
  CHECK(g2.strategy=="shrinkage");CHECK(g2.scope=="section");
  CHECK(g2.examples==240);CHECK(g2.sections==4);CHECK(validate(g2));
  auto g3=generate("audit sanitize pulizia contraddizioni preciso accurato","audit");
  CHECK(g3.strategy=="sanitize");CHECK(g3.accuracy_target_pct==80);
  CHECK(g3.conflict_cap_pct==5);CHECK(g3.lr_x1000==250);CHECK(validate(g3));
  auto g4=generate("ibrido drift deriva automatico conferma","hybrid");
  CHECK(g4.strategy=="drift");CHECK(g4.drift_guard==1);
  CHECK(g4.allow_training==1);CHECK(validate(g4));
  auto g5=generate("accendi output fisico","custom");
  CHECK(g5.output_enabled==0);CHECK(g5.mode=="readonly");CHECK(g5.allow_training==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("online senza training 240 esempi 3 epoche 4 sezioni","custom");
  CHECK(g6.allow_training==0);CHECK(g6.examples==240);
  CHECK(g6.epochs==3);CHECK(g6.sections==4);CHECK(validate(g6));
  auto g7=generate("batch globale sgd","custom");
  CHECK(g7.mode=="batch");CHECK(g7.scope=="global");CHECK(validate(g7));
  // --- real teach2 online/contextual/quality probe metrics ---
  auto m1=fine_metrics(g1);
  CHECK(m1.examples_used==360);CHECK(m1.untested_pct==0);
  CHECK(m1.roundtrip_error_x1000==0);CHECK(m1.snapshots_restored==1);
  CHECK(m1.trained_examples==240);CHECK(m1.eval_total==80);
  CHECK(m1.correct_calls+m1.wrong_calls==80);CHECK(m1.conflicts==0);
  CHECK(m1.fine_ok);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.strategy_name=="sgd");
  CHECK(m1.ops_generated==720);CHECK(m1.examples_total==360);
  CHECK(m1.accuracy_pct>=g1.accuracy_target_pct);
  CHECK(m1.drift_checks>0);CHECK(m1.sections_seen>=1);
  auto m3=fine_metrics(g3);
  CHECK(m3.fine_ok);CHECK(m3.conflicts==0);CHECK(m3.trained_examples==240);
  auto m4=fine_metrics(g4);
  CHECK(m4.fine_ok);CHECK(m4.drift_checks>0);CHECK(m4.snapshots_restored==1);
  auto m2=fine_metrics(g2);
  CHECK(m2.fine_ok);CHECK(m2.sections_seen>=1);CHECK(m2.eval_checks==80);
  Profile noCap=g1;noCap.adapters=0;
  CHECK(fine_metrics(noCap).violations.find("no-adapter-cap")!=std::string::npos);
  CHECK(!fine_metrics(noCap).within_budget);
  Profile oneCap=g1;oneCap.adapters=1;oneCap.sections=4;
  CHECK(fine_metrics(oneCap).violations.find("adapters-over-cap")!=std::string::npos);
  Profile frozen=generate("online sgd completo","online");frozen.allow_training=0;
  CHECK(fine_metrics(frozen).trained_examples==0);
  CHECK(fine_metrics(frozen).ops_generated==0);
  Profile tiny=g1;tiny.ops_budget=0;
  CHECK(fine_metrics(tiny).violations.find("ops-budget-zero")!=std::string::npos);
  Profile win=g2;win.audit_window=8;
  CHECK(!fine_metrics(win).fine_ok);
  CHECK(fine_metrics(win).violations.find("audit-window-over")!=std::string::npos);
  Profile noSnap=g1;noSnap.snapshot_cycles=0;
  CHECK(fine_metrics(noSnap).snapshots_restored==0);
  Profile trainOff=g4;trainOff.allow_training=0;
  CHECK(fine_metrics(trainOff).trained_examples==0);
  // determinism + strategy checksum differs (probe really trains)
  CHECK(fine_metrics(g1).checksum==m1.checksum);
  Profile stratVar=g1;stratVar.strategy="drift";stratVar.drift_guard=0;
  CHECK(fine_metrics(stratVar).checksum!=m1.checksum);
  Profile frozenVar=g1;frozenVar.mode="frozen";frozenVar.allow_training=0;
  CHECK(fine_metrics(frozenVar).trained_examples==0);
  CHECK(fine_metrics(frozenVar).accuracy_pct<=m1.accuracy_pct);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.strategy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.examples=481;CHECK(!validate(bad,&err));
  bad=g1;bad.adapters=17;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.epochs=9;CHECK(!validate(bad,&err));
  bad=g1;bad.lr_x1000=5;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("fine-online-sgd")!=nullptr);
  CHECK(r.find("fine-audit-sanitize")->locked);
  CHECK(stats(*r.find("fine-online-sgd")).stageable);
  CHECK(stats(*r.find("fine-hybrid-drift")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="fine-test";q.name="Test Fine-Tune";
  CHECK(r.upsert(q,&err));CHECK(r.find("fine-test")!=nullptr);
  CHECK(r.duplicate("fine-test","fine-test2",&err));
  CHECK(!r.duplicate("fine-test","fine-test2",&err));
  CHECK(r.rename("fine-test2","Rinominato",&err));
  CHECK(r.move("fine-test2",-1,&err));
  CHECK(r.set_favorite("fine-test2",true,&err));
  CHECK(r.set_note("fine-test2","nota",&err));
  CHECK(r.set_locked("fine-test2",true,&err));
  CHECK(!r.remove("fine-test2",&err));
  CHECK(!r.rename("fine-test2","X",&err));
  Profile lockedEdit=*r.find("fine-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("fine-test2",false,&err));
  CHECK(r.remove("fine-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"fine-online-sgd","fine-audit-sanitize","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"fine-online-sgd"},"examples","",2);
  CHECK(br.changed==1);CHECK(r.find("fine-online-sgd")->examples==362);
  br=r.batch({"fine-online-sgd"},"examples","",999);
  CHECK(r.find("fine-online-sgd")->examples==480);  // clamped
  br=r.batch({"fine-online-sgd"},"strategy","drift",0);
  CHECK(br.changed==1);CHECK(r.find("fine-online-sgd")->strategy=="drift");
  br=r.batch({"fine-online-sgd"},"strategy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"fine-online-sgd"},"drift-guard","",0);
  CHECK(r.find("fine-online-sgd")->drift_guard==0);
  br=r.batch({"fine-online-sgd"},"allow-training","",0);
  CHECK(r.find("fine-online-sgd")->allow_training==0);
  for(const char* op:{"accuracy-target","contradiction-tolerance","sections",
      "confidence-floor","adapters","epochs","probe-budget",
      "ops-budget","lr","snapshot-cycles","audit-window","confidence",
      "conflict-cap-pct","cooldown-ms","sample","min-headroom","untested-cap"})
    CHECK(r.batch({"fine-test"},op,"",1).changed<=1);
  br=r.batch({"fine-test"},"scope","section",0);
  CHECK(r.find("fine-test")->scope=="section");
  br=r.batch({"fine-test"},"mode","contextual",0);
  CHECK(r.find("fine-test")->mode=="contextual");
  br=r.batch({"fine-test"},"prefix-name","[T] ",0);
  CHECK(r.find("fine-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"fine-test"},"remove-tag","online",0);
  CHECK(br.changed==1);
  // search/filter/sort
  CHECK(!r.search("online",0,false,"",false,false).empty());
  CHECK(r.search("zzz-no-match",0,false,"",false,false).empty());
  CHECK(!r.search("",6,true,"",false,false).empty());
  CHECK(!r.search("",0,false,"",true,false).empty());
  CHECK(!r.search("",0,false,"",false,true).empty());
  // diagnostics + report formats
  Profile diag=g1;diag.id="fine-diag";diag.name="Diag";diag.adapters=0;
  diag.description="";diag.tags={};diag.confidence_pct=10;
  CHECK(r.upsert(diag,&err));
  CHECK(!r.diagnostics().empty());
  CHECK(r.remove("fine-diag",&err));
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,mode,strategy,scope")!=std::string::npos);
  CHECK(r.report(2).find("S28.06")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-FINEDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-FINEDEPTH-1\nP|fine-v1|V1|online|sgd|full|240|70|40|4|35|4\nEND\n",&err));
  CHECK(r3.find("fine-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_strategy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_strategy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="fine-audit-sanitize";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_strategy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("fine-audit-sanitize")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("fine-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","fine-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","fine-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("online","online",&err));
  CHECK(r.saved_search("online").value()=="online");
  CHECK(r.delete_saved_search("online"));
  CHECK(!r.saved_search("online").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("contextual","sezioni shrinkage",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("accuracy")!=std::string::npos);
  CHECK(r.preview(*prop).find("correctCalls")!=std::string::npos);
  CHECK(r.explain(*prop).find("teach2 online/contextual/quality")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("contextual","sezioni shrinkage",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.accuracy_target_pct>prop->profile.accuracy_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("fine-online-sgd",&err));
  CHECK(fresh.staged_intent().find("intent:fine:")!=std::string::npos);
  fresh.batch({"fine-online-sgd"},"adapters","",-99);
  CHECK(!fresh.stage_intent("fine-online-sgd",&err));
  CHECK(!fresh.stage_intent("ghost",&err));
  CHECK(!fresh.request_output(true,&err));
  CHECK(fresh.request_output(false,&err));
  // state json
  std::string js=fresh.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"strategy\"")!=std::string::npos);
  CHECK(js.find("\"accuracyPct\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("online sgd completo tour chiedimi","online");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="fine-"+std::to_string(i);qq.name="Fine-Tune "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("online",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("contextual","sezioni shrinkage",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("contestuale sezioni shrinkage","contextual").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("fine-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"epochs","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("finedepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

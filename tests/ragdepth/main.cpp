// S41.04 ragdepth tests: RAG registry + real lumen::converse3/5
// RAG probe (synthetic corpus, cited/extractive/rephrase/strict,
// unknown abstains, invented number/bad citation/output rejected).
// No LM/answer applied, TX OFF, stage intent only, output
// start never inferred from description.
#include "lumen/ragdepth/ragdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::ragdepth;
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
  auto g1=generate("concerto tour cited manuale citazioni, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.policy=="cited");
  CHECK(g1.scope=="manual");CHECK(g1.constraint_count==4);CHECK(g1.goal_count==3);CHECK(g1.takecontrol_required==0);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club rephrase diagnostica rapido","club");
  CHECK(g2.policy=="rephrase");CHECK(g2.scope=="diagnostics");CHECK(g2.allow_takecontrol==1);
  CHECK(g2.ttl_span==640);CHECK(g2.goal_count==1);CHECK(validate(g2));
  auto g3=generate("spettacolo teatrale strict patch delicato preciso","theatre");
  CHECK(g3.policy=="strict");CHECK(g3.scope=="patch");
  CHECK(g3.confidence_target_pct==95);CHECK(g3.safety_margin_pct==5);
  CHECK(g3.strict_gate==1);CHECK(validate(g3));
  auto g4=generate("broadcast studio balanced fixture qualita rigorosa","broadcast");
  CHECK(g4.policy=="balanced");CHECK(g4.scope=="fixture");
  CHECK(g4.confidence_target_pct==80);CHECK(g4.goal_count==2);CHECK(validate(g4));
  auto g5=generate("accendi griglia avvia output trasmetti ora invia dmx","custom");
  CHECK(g5.output_enabled==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("rephrase senza rephrase 6 fonti 12 turni group cap 300","custom");
  CHECK(g6.policy=="rephrase");CHECK(g6.allow_takecontrol==0);
  CHECK(g6.goal_count==6);CHECK(g6.probe_turns==12);CHECK(g6.group_cap==300);
  CHECK(validate(g6));
  auto g7=generate("extractive patch grande autosave 60 margine 10","custom");
  CHECK(g7.scope=="patch");CHECK(g7.ttl_span==3840);CHECK(g7.autosave_s==60);
  CHECK(g7.safety_margin_pct==10);CHECK(g7.takecontrol_required==1);CHECK(validate(g7));
  // --- real lumen::converse3/5 RAG probe metrics ---
  auto m1=rag_metrics(g1);
  CHECK(m1.intents_total>0);CHECK(m1.goals_used>=1);CHECK(m1.goals_used<=g1.goal_count);
  CHECK(m1.coverage_pct>=90);CHECK(m1.validations_pass==8);
  CHECK(m1.intents_failed==0);CHECK(m1.stale_conflicts==0);  // unknown question abstains
  CHECK(m1.intents_ok>0);CHECK(m1.turns_probed==g1.probe_turns);CHECK(m1.missing_constraints==0);
  CHECK(m1.constraint_hits==4);CHECK(m1.constraints_seen==4);
  CHECK(m1.probes_ok==m1.probes);CHECK(m1.probes>0);
  CHECK(m1.rag_ok);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.policy_name.rfind("cited:converse3-rag+converse5-verify",0)==0);
  CHECK(m1.scope_kind=="manual");CHECK(m1.violation_count==0);
  auto m4=rag_metrics(g4);
  CHECK(m4.coverage_pct>=90);CHECK(m4.rag_ok);
  CHECK(m4.policy_name.rfind("balanced:converse3-rag+converse5-verify",0)==0);
  auto m2=rag_metrics(g2);
  CHECK(m2.goals_used==1);CHECK(m2.coverage_pct>=90);
  CHECK(m2.intents_ok>0);
  // corpora over core (5 exercised): coverage drops, missing counted
  Profile sparse=g1;sparse.constraint_count=8;
  CHECK(rag_metrics(sparse).missing_constraints==3);
  CHECK(rag_metrics(sparse).coverage_pct<m1.coverage_pct);
  // repair passes measured, absent single goal
  Profile reo=g2;reo.goal_count=3;reo.repair_passes=3;reo.probe_turns=12;
  Profile noReo=reo;noReo.goal_count=1;
  CHECK(rag_metrics(noReo).constraint_hits==0);
  CHECK(rag_metrics(reo).repair_events>rag_metrics(noReo).repair_events);
  // citation required with patch scope is flagged, probe still runs
  Profile beatMon=g3;beatMon.scope="patch";beatMon.takecontrol_required=1;
  CHECK(rag_metrics(beatMon).probes_ok>0);
  CHECK(rag_metrics(beatMon).violations.find("citation-required-patch")!=std::string::npos);
  Profile lowB=g1;lowB.constraint_count=8;
  CHECK(rag_metrics(lowB).coverage_pct<m1.coverage_pct);
  Profile noVar=g1;noVar.constraint_count=0;
  CHECK(rag_metrics(noVar).violations.find("no-source")!=std::string::npos);
  CHECK(!rag_metrics(noVar).within_budget);
  Profile cap=g1;cap.intent_cache=2;
  CHECK(!rag_metrics(cap).rag_ok);
  CHECK(rag_metrics(cap).violations.find("rag-incomplete")!=std::string::npos);
  CHECK(rag_metrics(cap).violations.find("intent-cache-over")!=std::string::npos);
  // determinism + backend change checksum (probe really hashes)
  CHECK(rag_metrics(g1).checksum==m1.checksum);
  Profile rPlasma=g1;rPlasma.policy="strict";
  CHECK(rag_metrics(rPlasma).checksum!=m1.checksum);
  Profile big=g1;big.ttl_span=3840;big.reserve_intents=2160;
  CHECK(rag_metrics(big).probes_ok>0);  // probe bounded
  CHECK(rag_metrics(big).mean_cue_x100>0);
  Profile dense=g4;dense.probe_turns=32;
  CHECK(rag_metrics(dense).probes>rag_metrics(g4).probes);
  CHECK(rag_metrics(dense).mean_cue_x100>0);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.policy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.goal_count=9;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_turns=33;CHECK(!validate(bad,&err));
  bad=g1;bad.ttl_span=12345;CHECK(!validate(bad,&err));
  bad=g1;bad.RAG_pct=2;CHECK(!validate(bad,&err));
  bad=g1;bad.autosave_s=121;CHECK(!validate(bad,&err));
  bad=g1;bad.group_cap=401;CHECK(!validate(bad,&err));
  bad=g1;bad.reserve_intents=1081;CHECK(!validate(bad,&err));
  bad=g1;bad.control_tier=4;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("rag-concert-cited")!=nullptr);
  CHECK(r.find("rag-theatre-strict")->locked);
  CHECK(stats(*r.find("rag-concert-cited")).stageable);
  CHECK(stats(*r.find("rag-broadcast-balanced")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="rag-test";q.name="Test RAG";
  CHECK(r.upsert(q,&err));CHECK(r.find("rag-test")!=nullptr);
  CHECK(r.duplicate("rag-test","rag-test2",&err));
  CHECK(!r.duplicate("rag-test","rag-test2",&err));
  CHECK(r.rename("rag-test2","Rinominato",&err));
  CHECK(r.move("rag-test2",-1,&err));
  CHECK(r.set_favorite("rag-test2",true,&err));
  CHECK(r.set_note("rag-test2","nota",&err));
  CHECK(r.set_locked("rag-test2",true,&err));
  CHECK(!r.remove("rag-test2",&err));
  CHECK(!r.rename("rag-test2","X",&err));
  Profile lockedEdit=*r.find("rag-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("rag-test2",false,&err));
  CHECK(r.remove("rag-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"rag-concert-cited","rag-theatre-strict","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"rag-concert-cited"},"goal-count","",2);
  CHECK(br.changed==1);CHECK(r.find("rag-concert-cited")->goal_count==5);
  br=r.batch({"rag-concert-cited"},"goal-count","",99);
  CHECK(r.find("rag-concert-cited")->goal_count==8);  // clamped
  br=r.batch({"rag-concert-cited"},"policy","strict",0);
  CHECK(br.changed==1);CHECK(r.find("rag-concert-cited")->policy=="strict");
  br=r.batch({"rag-concert-cited"},"policy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"rag-concert-cited"},"strict-gate","",0);
  CHECK(r.find("rag-concert-cited")->strict_gate==0);
  br=r.batch({"rag-concert-cited"},"allow-takecontrol","",1);
  CHECK(r.find("rag-concert-cited")->allow_takecontrol==1);
  for(const char* op:{"confidence-target","safety-margin","spare-cues",
      "confidence-floor","constraint-count","probe-turns","probe-budget",
      "warning-budget","ttl-span","repair-passes","intent-cache","confidence",
      "warning-cap-pct","confirm-timeout","RAG-pct","min-headroom","cue-cap",
      "reserve-intents","autosave","group-cap","takecontrol-required","control-tier"})
    CHECK(r.batch({"rag-test"},op,"",1).changed<=1);
  br=r.batch({"rag-test"},"scope","patch",0);
  CHECK(r.find("rag-test")->scope=="patch");
  br=r.batch({"rag-test"},"purpose","club",0);
  CHECK(r.find("rag-test")->purpose=="club");
  br=r.batch({"rag-test"},"prefix-name","[T] ",0);
  CHECK(r.find("rag-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"rag-test"},"remove-tag","concert",0);
  CHECK(br.changed==1);
  // search/filter/sort
  CHECK(!r.search("concert",0,false,"",false,false).empty());
  CHECK(r.search("zzz-no-match",0,false,"",false,false).empty());
  CHECK(!r.search("",6,true,"",false,false).empty());
  CHECK(!r.search("",0,false,"",true,false).empty());
  CHECK(!r.search("",0,false,"",false,true).empty());
  // diagnostics + report formats
  CHECK(!r.diagnostics().empty());
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,purpose,policy,scope")!=std::string::npos);
  CHECK(r.report(2).find("S41.04")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-RAGDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-RAGDEPTH-1\nP|rag-v1|V1|concert|cited|manual|2|85|10|4|35|4\nEND\n",&err));
  CHECK(r3.find("rag-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_policy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_policy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="rag-theatre-strict";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_policy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("rag-theatre-strict")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("rag-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","rag-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","rag-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));
  CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","rephrase diagnostica",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("coverage")!=std::string::npos);
  CHECK(r.preview(*prop).find("validationsPass")!=std::string::npos);
  CHECK(r.explain(*prop).find("bounded")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","rephrase diagnostica",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.confidence_target_pct>prop->profile.confidence_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("rag-concert-cited",&err));
  CHECK(fresh.staged_intent().find("intent:ragdepth:")!=std::string::npos);
  fresh.batch({"rag-concert-cited"},"constraint-count","",-4);
  CHECK(!fresh.stage_intent("rag-concert-cited",&err));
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
      Profile base=generate("concerto tour cited chiedimi","concert");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="rag-"+std::to_string(i);qq.name="Hand "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","rephrase diagnostica",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club rephrase diagnostica","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("rag-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"probe-turns","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("ragdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

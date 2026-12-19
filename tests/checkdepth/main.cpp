// S30.03 checkdepth tests: checker registry + real lumen::rigcheck
// diagnostics/checklist probe (synthetic rig, patch/power/safety
// overlap/low-voltage/unpatched, sign-off/waiver/reports).
// No show read/applied, TX OFF, stage intent only, output
// start never inferred from description.
#include "lumen/checkdepth/checkdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::checkdepth;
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
  auto g1=generate("concerto tour advisory universo, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.policy=="advisory");
  CHECK(g1.scope=="universe");CHECK(g1.category_count==4);CHECK(g1.universe_count==3);CHECK(g1.waiver_required==0);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club powerfirst gruppo rapido","club");
  CHECK(g2.policy=="powerfirst");CHECK(g2.scope=="group");CHECK(g2.allow_waiver==1);
  CHECK(g2.rule_span==640);CHECK(g2.universe_count==1);CHECK(validate(g2));
  auto g3=generate("spettacolo teatrale strict foglio delicato preciso","theatre");
  CHECK(g3.policy=="strict");CHECK(g3.scope=="show");
  CHECK(g3.pass_target_pct==95);CHECK(g3.voltage_margin_pct==5);
  CHECK(g3.strict_gate==1);CHECK(validate(g3));
  auto g4=generate("broadcast studio balanced rig qualita rigorosa","broadcast");
  CHECK(g4.policy=="balanced");CHECK(g4.scope=="rig");
  CHECK(g4.pass_target_pct==80);CHECK(g4.universe_count==2);CHECK(validate(g4));
  auto g5=generate("accendi griglia avvia output trasmetti ora invia dmx","custom");
  CHECK(g5.output_enabled==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("powerfirst senza waiver 6 universi 12 righe fixture cap 300","custom");
  CHECK(g6.policy=="powerfirst");CHECK(g6.allow_waiver==0);
  CHECK(g6.universe_count==6);CHECK(g6.probe_fixtures==12);CHECK(g6.fixture_cap==300);
  CHECK(validate(g6));
  auto g7=generate("patchfirst rig grande autosave 60 gap 10","custom");
  CHECK(g7.scope=="rig");CHECK(g7.rule_span==3840);CHECK(g7.autosave_s==60);
  CHECK(g7.voltage_margin_pct==10);CHECK(g7.waiver_required==1);CHECK(validate(g7));
  // --- real lumen::rigcheck diagnostics/checklist probe metrics ---
  auto m1=check_metrics(g1);
  CHECK(m1.checks_total>0);CHECK(m1.universes_used==1);
  CHECK(m1.coverage_pct>=90);CHECK(m1.checks_pass>0);
  CHECK(m1.fixtures_failed==0);CHECK(m1.checks_conflict==0);
  CHECK(m1.fixtures_ok==g1.probe_fixtures);CHECK(m1.missing_categories==0);
  CHECK(m1.category_hits==4);CHECK(m1.categories_seen==4);
  CHECK(m1.probes_ok==m1.probes);CHECK(m1.probes>0);
  CHECK(m1.check_ok);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.policy_name.rfind("advisory:rigcheck",0)==0);
  CHECK(m1.scope_kind=="universe");CHECK(m1.violation_count==0);
  auto m4=check_metrics(g4);
  CHECK(m4.coverage_pct>=90);CHECK(m4.check_ok);
  CHECK(m4.policy_name.rfind("balanced:rigcheck",0)==0);
  auto m2=check_metrics(g2);
  CHECK(m2.universes_used==1);CHECK(m2.coverage_pct>=90);
  CHECK(m2.fixtures_ok==g2.probe_fixtures);
  // sparse fixture-cap at low check-pct: coverage below blended spectrum
  Profile sparse=g1;sparse.universe_count=1;sparse.probe_fixtures=32;sparse.voltage_margin_pct=20;sparse.allow_waiver=0;
  CHECK(check_metrics(sparse).checks_conflict>0);
  CHECK(check_metrics(sparse).coverage_pct<m1.coverage_pct);
  // repair passes measured, absent single universe
  Profile reo=g2;reo.universe_count=3;reo.recheck_passes=3;reo.probe_fixtures=12;
  Profile noReo=reo;noReo.universe_count=1;
  CHECK(check_metrics(noReo).category_hits==0);
  CHECK(check_metrics(reo).recheck_events>check_metrics(noReo).recheck_events);
  // waiver required with rig scope is flagged, probe still runs
  Profile beatMon=g3;beatMon.scope="rig";beatMon.waiver_required=1;
  CHECK(check_metrics(beatMon).probes_ok>0);
  CHECK(check_metrics(beatMon).violations.find("waiver-required-rig")!=std::string::npos);
  Profile lowB=g1;lowB.category_count=8;
  CHECK(check_metrics(lowB).coverage_pct<m1.coverage_pct);
  Profile noVar=g1;noVar.category_count=0;
  CHECK(check_metrics(noVar).violations.find("no-category")!=std::string::npos);
  CHECK(!check_metrics(noVar).within_budget);
  Profile cap=g1;cap.issue_cache=2;
  CHECK(!check_metrics(cap).check_ok);
  CHECK(check_metrics(cap).violations.find("check-incomplete")!=std::string::npos);
  CHECK(check_metrics(cap).violations.find("issue-cache-over")!=std::string::npos);
  // determinism + backend change checksum (probe really hashes)
  CHECK(check_metrics(g1).checksum==m1.checksum);
  Profile rPlasma=g1;rPlasma.policy="strict";
  CHECK(check_metrics(rPlasma).checksum!=m1.checksum);
  Profile big=g1;big.rule_span=3840;big.reserve_checks=2160;
  CHECK(check_metrics(big).probes_ok>0);  // probe rig bounded
  CHECK(check_metrics(big).mean_footprint_x100>0);
  Profile dense=g4;dense.probe_fixtures=32;
  CHECK(check_metrics(dense).checks_total>check_metrics(g4).checks_total);
  CHECK(check_metrics(dense).mean_footprint_x100>0);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.policy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.universe_count=9;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_fixtures=33;CHECK(!validate(bad,&err));
  bad=g1;bad.rule_span=12345;CHECK(!validate(bad,&err));
  bad=g1;bad.check_pct=2;CHECK(!validate(bad,&err));
  bad=g1;bad.autosave_s=121;CHECK(!validate(bad,&err));
  bad=g1;bad.fixture_cap=401;CHECK(!validate(bad,&err));
  bad=g1;bad.reserve_checks=1081;CHECK(!validate(bad,&err));
  bad=g1;bad.severity_tier=4;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("check-concert-advisory")!=nullptr);
  CHECK(r.find("check-theatre-strict")->locked);
  CHECK(stats(*r.find("check-concert-advisory")).stageable);
  CHECK(stats(*r.find("check-broadcast-balanced")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="check-test";q.name="Test Checker";
  CHECK(r.upsert(q,&err));CHECK(r.find("check-test")!=nullptr);
  CHECK(r.duplicate("check-test","check-test2",&err));
  CHECK(!r.duplicate("check-test","check-test2",&err));
  CHECK(r.rename("check-test2","Rinominato",&err));
  CHECK(r.move("check-test2",-1,&err));
  CHECK(r.set_favorite("check-test2",true,&err));
  CHECK(r.set_note("check-test2","nota",&err));
  CHECK(r.set_locked("check-test2",true,&err));
  CHECK(!r.remove("check-test2",&err));
  CHECK(!r.rename("check-test2","X",&err));
  Profile lockedEdit=*r.find("check-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("check-test2",false,&err));
  CHECK(r.remove("check-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"check-concert-advisory","check-theatre-strict","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"check-concert-advisory"},"universe-count","",2);
  CHECK(br.changed==1);CHECK(r.find("check-concert-advisory")->universe_count==5);
  br=r.batch({"check-concert-advisory"},"universe-count","",99);
  CHECK(r.find("check-concert-advisory")->universe_count==8);  // clamped
  br=r.batch({"check-concert-advisory"},"policy","strict",0);
  CHECK(br.changed==1);CHECK(r.find("check-concert-advisory")->policy=="strict");
  br=r.batch({"check-concert-advisory"},"policy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"check-concert-advisory"},"strict-gate","",0);
  CHECK(r.find("check-concert-advisory")->strict_gate==0);
  br=r.batch({"check-concert-advisory"},"allow-waiver","",1);
  CHECK(r.find("check-concert-advisory")->allow_waiver==1);
  for(const char* op:{"pass-target","voltage-margin","spare-checks",
      "confidence-floor","category-count","probe-fixtures","probe-budget",
      "blocker-budget","rule-span","recheck-passes","issue-cache","confidence",
      "warning-cap-pct","signoff-timeout","check-pct","min-headroom","issue-cap",
      "reserve-checks","autosave","fixture-cap","waiver-required","severity-tier"})
    CHECK(r.batch({"check-test"},op,"",1).changed<=1);
  br=r.batch({"check-test"},"scope","rig",0);
  CHECK(r.find("check-test")->scope=="rig");
  br=r.batch({"check-test"},"purpose","club",0);
  CHECK(r.find("check-test")->purpose=="club");
  br=r.batch({"check-test"},"prefix-name","[T] ",0);
  CHECK(r.find("check-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"check-test"},"remove-tag","concert",0);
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
  CHECK(r.report(2).find("S30.03")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-CHECKDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-CHECKDEPTH-1\nP|check-v1|V1|concert|advisory|universe|2|85|10|4|35|4\nEND\n",&err));
  CHECK(r3.find("check-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_policy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_policy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="check-theatre-strict";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_policy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("check-theatre-strict")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("check-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","check-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","check-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));
  CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","powerfirst gruppo",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("coverage")!=std::string::npos);
  CHECK(r.preview(*prop).find("checksPass")!=std::string::npos);
  CHECK(r.explain(*prop).find("bounded")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","powerfirst gruppo",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.pass_target_pct>prop->profile.pass_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("check-concert-advisory",&err));
  CHECK(fresh.staged_intent().find("intent:check:")!=std::string::npos);
  fresh.batch({"check-concert-advisory"},"category-count","",-4);
  CHECK(!fresh.stage_intent("check-concert-advisory",&err));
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
      Profile base=generate("concerto tour advisory chiedimi","concert");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="check-"+std::to_string(i);qq.name="Check "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","powerfirst gruppo",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club powerfirst gruppo","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("check-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"probe-fixtures","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("checkdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

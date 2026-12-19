// S07.01 griddepth tests: grid registry + real lumen::patch2
// PatchSpreadsheet probe (synthetic PatchManager, occupancy/
// conflicts/validateCell/fill/CSV round-trip/attributeAddress).
// No show patch applied, TX OFF, stage intent only, output
// start never inferred from description.
#include "lumen/griddepth/griddepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::griddepth;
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
  auto g1=generate("concerto tour sequential universo, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.policy=="sequential");
  CHECK(g1.scope=="universe");CHECK(g1.column_count==4);CHECK(g1.universe_count==3);CHECK(g1.wrap_required==0);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club bestfit gruppo rapido","club");
  CHECK(g2.policy=="bestfit");CHECK(g2.scope=="group");CHECK(g2.allow_wrap==1);
  CHECK(g2.span_slots==640);CHECK(g2.universe_count==1);CHECK(validate(g2));
  auto g3=generate("spettacolo teatrale strict foglio delicato preciso","theatre");
  CHECK(g3.policy=="strict");CHECK(g3.scope=="sheet");
  CHECK(g3.fill_target_pct==95);CHECK(g3.gap_slots==5);
  CHECK(g3.strict_quality==1);CHECK(validate(g3));
  auto g4=generate("broadcast studio balanced rig qualita rigorosa","broadcast");
  CHECK(g4.policy=="balanced");CHECK(g4.scope=="rig");
  CHECK(g4.fill_target_pct==80);CHECK(g4.universe_count==2);CHECK(validate(g4));
  auto g5=generate("accendi griglia avvia output trasmetti ora invia dmx","custom");
  CHECK(g5.output_enabled==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("bestfit senza wrap 6 universi 12 righe fixture cap 300","custom");
  CHECK(g6.policy=="bestfit");CHECK(g6.allow_wrap==0);
  CHECK(g6.universe_count==6);CHECK(g6.probe_fixtures==12);CHECK(g6.fixture_cap==300);
  CHECK(validate(g6));
  auto g7=generate("aligned rig grande autosave 60 gap 10","custom");
  CHECK(g7.scope=="rig");CHECK(g7.span_slots==3840);CHECK(g7.autosave_s==60);
  CHECK(g7.gap_slots==10);CHECK(g7.wrap_required==1);CHECK(validate(g7));
  // --- real lumen::patch2 spreadsheet probe metrics ---
  auto m1=grid_metrics(g1);
  CHECK(m1.slots_total>0);CHECK(m1.universes_used==1);
  CHECK(m1.coverage_pct>=90);CHECK(m1.slots_placed>0);
  CHECK(m1.fixtures_failed==0);CHECK(m1.slots_conflict==0);
  CHECK(m1.fixtures_ok==g1.probe_fixtures);CHECK(m1.missing_columns==0);
  CHECK(m1.column_hits==4);CHECK(m1.columns_seen==4);
  CHECK(m1.probes_ok==m1.probes);CHECK(m1.probes>0);
  CHECK(m1.grid_ok);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.policy_name.rfind("sequential:patch2",0)==0);
  CHECK(m1.scope_kind=="universe");CHECK(m1.violation_count==0);
  auto m4=grid_metrics(g4);
  CHECK(m4.coverage_pct>=90);CHECK(m4.grid_ok);
  CHECK(m4.policy_name.rfind("balanced:patch2",0)==0);
  auto m2=grid_metrics(g2);
  CHECK(m2.universes_used==1);CHECK(m2.coverage_pct>=90);
  CHECK(m2.fixtures_ok==g2.probe_fixtures);
  // sparse fixture-cap at low fill-pct: coverage below blended spectrum
  Profile sparse=g1;sparse.universe_count=1;sparse.probe_fixtures=32;sparse.gap_slots=20;sparse.allow_wrap=0;
  CHECK(grid_metrics(sparse).slots_conflict>0);
  CHECK(grid_metrics(sparse).coverage_pct<m1.coverage_pct);
  // repair passes measured, absent single universe
  Profile reo=g2;reo.universe_count=3;reo.fill_passes=3;reo.probe_fixtures=12;
  Profile noReo=reo;noReo.universe_count=1;
  CHECK(grid_metrics(noReo).column_hits==0);
  CHECK(grid_metrics(reo).repair_passes>grid_metrics(noReo).repair_passes);
  // wrap required with rig scope is flagged, probe still runs
  Profile beatMon=g3;beatMon.scope="rig";beatMon.wrap_required=1;
  CHECK(grid_metrics(beatMon).probes_ok>0);
  CHECK(grid_metrics(beatMon).violations.find("wrap-required-rig")!=std::string::npos);
  Profile lowB=g1;lowB.column_count=8;
  CHECK(grid_metrics(lowB).coverage_pct<m1.coverage_pct);
  Profile noVar=g1;noVar.column_count=0;
  CHECK(grid_metrics(noVar).violations.find("no-column")!=std::string::npos);
  CHECK(!grid_metrics(noVar).within_budget);
  Profile cap=g1;cap.row_cache=2;
  CHECK(!grid_metrics(cap).grid_ok);
  CHECK(grid_metrics(cap).violations.find("grid-incomplete")!=std::string::npos);
  CHECK(grid_metrics(cap).violations.find("row-cache-over")!=std::string::npos);
  // determinism + backend change checksum (probe really hashes)
  CHECK(grid_metrics(g1).checksum==m1.checksum);
  Profile rPlasma=g1;rPlasma.policy="strict";
  CHECK(grid_metrics(rPlasma).checksum!=m1.checksum);
  Profile big=g1;big.span_slots=3840;big.reserve_slots=2160;
  CHECK(grid_metrics(big).probes_ok>0);  // probe patch bounded
  CHECK(grid_metrics(big).mean_footprint_x100>0);
  Profile dense=g4;dense.probe_fixtures=32;
  CHECK(grid_metrics(dense).slots_total>grid_metrics(g4).slots_total);
  CHECK(grid_metrics(dense).mean_footprint_x100>0);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.policy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.universe_count=9;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_fixtures=33;CHECK(!validate(bad,&err));
  bad=g1;bad.span_slots=12345;CHECK(!validate(bad,&err));
  bad=g1;bad.fill_pct=2;CHECK(!validate(bad,&err));
  bad=g1;bad.autosave_s=121;CHECK(!validate(bad,&err));
  bad=g1;bad.fixture_cap=401;CHECK(!validate(bad,&err));
  bad=g1;bad.reserve_slots=1081;CHECK(!validate(bad,&err));
  bad=g1;bad.fill_tier=4;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("grid-concert-sequential")!=nullptr);
  CHECK(r.find("grid-theatre-strict")->locked);
  CHECK(stats(*r.find("grid-concert-sequential")).stageable);
  CHECK(stats(*r.find("grid-broadcast-balanced")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="grid-test";q.name="Test Grid";
  CHECK(r.upsert(q,&err));CHECK(r.find("grid-test")!=nullptr);
  CHECK(r.duplicate("grid-test","grid-test2",&err));
  CHECK(!r.duplicate("grid-test","grid-test2",&err));
  CHECK(r.rename("grid-test2","Rinominato",&err));
  CHECK(r.move("grid-test2",-1,&err));
  CHECK(r.set_favorite("grid-test2",true,&err));
  CHECK(r.set_note("grid-test2","nota",&err));
  CHECK(r.set_locked("grid-test2",true,&err));
  CHECK(!r.remove("grid-test2",&err));
  CHECK(!r.rename("grid-test2","X",&err));
  Profile lockedEdit=*r.find("grid-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("grid-test2",false,&err));
  CHECK(r.remove("grid-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"grid-concert-sequential","grid-theatre-strict","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"grid-concert-sequential"},"universe-count","",2);
  CHECK(br.changed==1);CHECK(r.find("grid-concert-sequential")->universe_count==5);
  br=r.batch({"grid-concert-sequential"},"universe-count","",99);
  CHECK(r.find("grid-concert-sequential")->universe_count==8);  // clamped
  br=r.batch({"grid-concert-sequential"},"policy","strict",0);
  CHECK(br.changed==1);CHECK(r.find("grid-concert-sequential")->policy=="strict");
  br=r.batch({"grid-concert-sequential"},"policy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"grid-concert-sequential"},"strict-quality","",0);
  CHECK(r.find("grid-concert-sequential")->strict_quality==0);
  br=r.batch({"grid-concert-sequential"},"allow-wrap","",1);
  CHECK(r.find("grid-concert-sequential")->allow_wrap==1);
  for(const char* op:{"fill-target","gap-slots","spare-rows",
      "confidence-floor","column-count","probe-fixtures","probe-budget",
      "error-budget","span-slots","fill-passes","row-cache","confidence",
      "free-cap-pct","lock-timeout","fill-pct","min-headroom","slot-cap",
      "reserve-slots","autosave","fixture-cap","wrap-required","fill-tier"})
    CHECK(r.batch({"grid-test"},op,"",1).changed<=1);
  br=r.batch({"grid-test"},"scope","rig",0);
  CHECK(r.find("grid-test")->scope=="rig");
  br=r.batch({"grid-test"},"purpose","club",0);
  CHECK(r.find("grid-test")->purpose=="club");
  br=r.batch({"grid-test"},"prefix-name","[T] ",0);
  CHECK(r.find("grid-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"grid-test"},"remove-tag","concert",0);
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
  CHECK(r.report(2).find("S07.01")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-GRIDDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-GRIDDEPTH-1\nP|grid-v1|V1|concert|sequential|universe|2|85|10|4|35|4\nEND\n",&err));
  CHECK(r3.find("grid-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_policy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_policy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="grid-theatre-strict";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_policy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("grid-theatre-strict")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("grid-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","grid-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","grid-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));
  CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","bestfit gruppo",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("coverage")!=std::string::npos);
  CHECK(r.preview(*prop).find("slotsPlaced")!=std::string::npos);
  CHECK(r.explain(*prop).find("bounded")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","bestfit gruppo",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.fill_target_pct>prop->profile.fill_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("grid-concert-sequential",&err));
  CHECK(fresh.staged_intent().find("intent:grid:")!=std::string::npos);
  fresh.batch({"grid-concert-sequential"},"column-count","",-4);
  CHECK(!fresh.stage_intent("grid-concert-sequential",&err));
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
      Profile base=generate("concerto tour sequential chiedimi","concert");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="grid-"+std::to_string(i);qq.name="Grid "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","bestfit gruppo",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club bestfit gruppo","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("grid-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"probe-fixtures","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("griddepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

// S03.01 sqldepth tests: DB registry + real lumen::persist probe
// (dynamic SQLite availability/version, schema v2, SHA-256/CRC-32
// over bounded synthetic payload, table/index accounting).
// No DB file opened/written, TX OFF, stage intent only, output
// start never inferred from description.
#include "lumen/sqldepth/sqldepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::sqldepth;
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
  auto g1=generate("concerto tour sqlite wal progetto, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.policy=="wal");
  CHECK(g1.scope=="project");CHECK(g1.index_count==4);CHECK(g1.table_groups==3);CHECK(g1.wal_required==1);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club appendlog backup rapido","club");
  CHECK(g2.policy=="appendlog");CHECK(g2.scope=="backup");CHECK(g2.allow_fallback==1);
  CHECK(g2.payload_kb==640);CHECK(g2.table_groups==1);CHECK(validate(g2));
  auto g3=generate("spettacolo teatrale strict progetto delicato preciso","theatre");
  CHECK(g3.policy=="strict");CHECK(g3.scope=="project");
  CHECK(g3.integrity_target_pct==95);CHECK(g3.checkpoint_pct==5);
  CHECK(g3.strict_quality==1);CHECK(validate(g3));
  auto g4=generate("broadcast studio auto asset qualita rigorosa","broadcast");
  CHECK(g4.policy=="auto");CHECK(g4.scope=="asset");
  CHECK(g4.integrity_target_pct==80);CHECK(g4.table_groups==2);CHECK(validate(g4));
  auto g5=generate("accendi database avvia output trasmetti ora invia dmx","custom");
  CHECK(g5.output_enabled==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("appendlog senza fallback 6 tabelle 12 righe 300 asset","custom");
  CHECK(g6.policy=="appendlog");CHECK(g6.allow_fallback==0);
  CHECK(g6.table_groups==6);CHECK(g6.probe_rows==12);CHECK(g6.asset_cap==300);
  CHECK(validate(g6));
  auto g7=generate("wal recent grande autosave 60 checkpoint 10","custom");
  CHECK(g7.scope=="recent");CHECK(g7.payload_kb==3840);CHECK(g7.autosave_s==60);
  CHECK(g7.checkpoint_pct==10);CHECK(g7.wal_required==1);CHECK(validate(g7));
  // --- real lumen::persist probe metrics ---
  auto m1=db_metrics(g1);
  CHECK(m1.bytes_total>0);CHECK(m1.tables_used==3);
  CHECK(m1.coverage_pct>=90);CHECK(m1.bytes_verified>0);
  CHECK(m1.rows_failed==0);CHECK(m1.bytes_unverified2==0);
  CHECK(m1.rows_ok==g1.probe_rows);CHECK(m1.missing_indexes==1);
  CHECK(m1.index_hits==3);CHECK(m1.indexes_seen==3);
  CHECK(m1.probes_ok==m1.probes);CHECK(m1.probes>0);
  CHECK(m1.db_ok);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.backend_name.rfind("wal:sqlite",0)==0);
  CHECK(m1.scope_kind=="project");CHECK(m1.violation_count==1);
  auto m4=db_metrics(g4);
  CHECK(m4.coverage_pct>=90);CHECK(m4.db_ok);
  CHECK(m4.backend_name.rfind("auto:sqlite",0)==0);
  auto m2=db_metrics(g2);
  CHECK(m2.tables_used==1);CHECK(m2.coverage_pct>=90);
  CHECK(m2.rows_ok==g2.probe_rows);
  // sparse asset-cap at low sync-pct: coverage below blended spectrum
  Profile sparse=g1;sparse.policy="asset-cap";sparse.table_groups=1;sparse.sync_pct=30;
  CHECK(db_metrics(sparse).bytes_unverified2>0);
  CHECK(db_metrics(sparse).coverage_pct<m1.coverage_pct);
  // vacuum passes measured, absent single table group
  Profile reo=g2;reo.table_groups=3;reo.vacuum_steps=3;reo.probe_rows=12;
  Profile noReo=reo;noReo.table_groups=1;
  CHECK(db_metrics(noReo).index_hits==0);
  CHECK(db_metrics(reo).vacuum_passes>db_metrics(noReo).vacuum_passes);
  // wal required with recent scope is flagged, probe still runs
  Profile beatMon=g3;beatMon.scope="recent";beatMon.wal_required=1;
  CHECK(db_metrics(beatMon).probes_ok>0);
  CHECK(db_metrics(beatMon).violations.find("wal-required-recent")!=std::string::npos);
  Profile lowB=g1;lowB.sync_pct=10;
  CHECK(db_metrics(lowB).coverage_pct<m1.coverage_pct);
  Profile noVar=g1;noVar.index_count=0;
  CHECK(db_metrics(noVar).violations.find("no-index")!=std::string::npos);
  CHECK(!db_metrics(noVar).within_budget);
  Profile cap=g1;cap.page_cache=2;
  CHECK(!db_metrics(cap).db_ok);
  CHECK(db_metrics(cap).violations.find("db-incomplete")!=std::string::npos);
  CHECK(db_metrics(cap).violations.find("page-cache-over")!=std::string::npos);
  // determinism + backend change checksum (probe really hashes)
  CHECK(db_metrics(g1).checksum==m1.checksum);
  Profile rPlasma=g1;rPlasma.policy="strict";
  CHECK(db_metrics(rPlasma).checksum!=m1.checksum);
  Profile big=g1;big.payload_kb=3840;big.journal_kb=2160;
  CHECK(db_metrics(big).probes_ok>0);  // probe payload bounded
  CHECK(db_metrics(big).mean_row_bytes_x100>0);
  Profile dense=g4;dense.probe_rows=32;
  CHECK(db_metrics(dense).bytes_total>db_metrics(g4).bytes_total);
  CHECK(db_metrics(dense).mean_row_bytes_x100>0);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.policy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.table_groups=9;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_rows=33;CHECK(!validate(bad,&err));
  bad=g1;bad.payload_kb=12345;CHECK(!validate(bad,&err));
  bad=g1;bad.sync_pct=2;CHECK(!validate(bad,&err));
  bad=g1;bad.autosave_s=121;CHECK(!validate(bad,&err));
  bad=g1;bad.asset_cap=401;CHECK(!validate(bad,&err));
  bad=g1;bad.journal_kb=1081;CHECK(!validate(bad,&err));
  bad=g1;bad.backend_tier=4;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("sql-concert-sqlite")!=nullptr);
  CHECK(r.find("sql-theatre-strict")->locked);
  CHECK(stats(*r.find("sql-concert-sqlite")).stageable);
  CHECK(stats(*r.find("sql-broadcast-auto")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="sql-test";q.name="Test DB";
  CHECK(r.upsert(q,&err));CHECK(r.find("sql-test")!=nullptr);
  CHECK(r.duplicate("sql-test","sql-test2",&err));
  CHECK(!r.duplicate("sql-test","sql-test2",&err));
  CHECK(r.rename("sql-test2","Rinominato",&err));
  CHECK(r.move("sql-test2",-1,&err));
  CHECK(r.set_favorite("sql-test2",true,&err));
  CHECK(r.set_note("sql-test2","nota",&err));
  CHECK(r.set_locked("sql-test2",true,&err));
  CHECK(!r.remove("sql-test2",&err));
  CHECK(!r.rename("sql-test2","X",&err));
  Profile lockedEdit=*r.find("sql-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("sql-test2",false,&err));
  CHECK(r.remove("sql-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"sql-concert-sqlite","sql-theatre-strict","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"sql-concert-sqlite"},"table-groups","",2);
  CHECK(br.changed==1);CHECK(r.find("sql-concert-sqlite")->table_groups==5);
  br=r.batch({"sql-concert-sqlite"},"table-groups","",99);
  CHECK(r.find("sql-concert-sqlite")->table_groups==8);  // clamped
  br=r.batch({"sql-concert-sqlite"},"policy","strict",0);
  CHECK(br.changed==1);CHECK(r.find("sql-concert-sqlite")->policy=="strict");
  br=r.batch({"sql-concert-sqlite"},"policy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"sql-concert-sqlite"},"strict-quality","",0);
  CHECK(r.find("sql-concert-sqlite")->strict_quality==0);
  br=r.batch({"sql-concert-sqlite"},"allow-fallback","",1);
  CHECK(r.find("sql-concert-sqlite")->allow_fallback==1);
  for(const char* op:{"integrity-target","reactivity","backup-keep",
      "confidence-floor","index_count","probe-rows","probe-budget",
      "error-budget","payload-kb","vacuum-steps","page-cache","confidence",
      "wal-cap-pct","lock-timeout","sync-pct","min-headroom","byte-cap",
      "height","autosave_s","asset-cap","wal-required","backend_tier"})
    CHECK(r.batch({"sql-test"},op,"",1).changed<=1);
  br=r.batch({"sql-test"},"scope","recent",0);
  CHECK(r.find("sql-test")->scope=="recent");
  br=r.batch({"sql-test"},"purpose","club",0);
  CHECK(r.find("sql-test")->purpose=="club");
  br=r.batch({"sql-test"},"prefix-name","[T] ",0);
  CHECK(r.find("sql-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"sql-test"},"remove-tag","concert",0);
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
  CHECK(r.report(2).find("S03.01")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-SQLDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-SQLDEPTH-1\nP|sql-v1|V1|concert|sqlite|project|2|85|10|4|35|4\nEND\n",&err));
  CHECK(r3.find("sql-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_policy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_policy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="sql-theatre-strict";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_policy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("sql-theatre-strict")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("sql-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","sql-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","sql-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));
  CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","appendlog backup",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("coverage")!=std::string::npos);
  CHECK(r.preview(*prop).find("bytesVerified")!=std::string::npos);
  CHECK(r.explain(*prop).find("bounded")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","appendlog backup",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.integrity_target_pct>prop->profile.integrity_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("sql-concert-sqlite",&err));
  CHECK(fresh.staged_intent().find("intent:sql:")!=std::string::npos);
  fresh.batch({"sql-concert-sqlite"},"index-count","",-4);
  CHECK(!fresh.stage_intent("sql-concert-sqlite",&err));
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
      Profile base=generate("concerto tour sqlite wal chiedimi","concert");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="sql-"+std::to_string(i);qq.name="Sql "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","appendlog backup",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club appendlog backup","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("sql-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"probe-rows","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("sqldepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

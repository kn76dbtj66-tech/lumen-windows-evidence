// S24.06 netreddepth tests: network redundancy registry + real
// lumen::netred dual-path SIM probe (first-arrival dedupe, health/
// hysteresis/holdoff, SIM link-down failover/recover). No socket/
// NIC/switch, TX OFF, stage intent only, output never inferred.
#include "lumen/netreddepth/netreddepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::netreddepth;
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
  auto g1=generate("concerto tour doppia rete ridondante completo, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.policy=="redundant");
  CHECK(g1.scope=="full");CHECK(g1.universes==8);CHECK(g1.paths==2);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club solo a dedupe rapido","club");
  CHECK(g2.policy=="only-a");CHECK(g2.scope=="dedupe");CHECK(validate(g2));
  auto g3=generate("spettacolo teatrale ridondanza failover preciso accurato","theatre");
  CHECK(g3.policy=="redundant");CHECK(g3.scope=="failover");
  CHECK(g3.accept_target_pct==90);CHECK(g3.loss_tolerance_pct==10);
  CHECK(validate(g3));
  auto g4=generate("broadcast studio manuale misto split automatico","broadcast");
  CHECK(g4.policy=="manual");CHECK(g4.scope=="mixed");CHECK(validate(g4));
  auto g5=generate("trasmetti artnet out invia dmx output fisico","custom");
  CHECK(g5.output_enabled==0);CHECK(g5.policy=="manual");
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("ridondante senza failover 8 universi 12 tick","custom");
  CHECK(g6.policy=="redundant");CHECK(g6.allow_failover==0);CHECK(g6.fault_steps==0);
  CHECK(g6.universes==8);CHECK(g6.probe_ticks==12);CHECK(validate(g6));
  auto g7=generate("ridondante misto mixed delicato","custom");
  CHECK(g7.scope=="mixed");CHECK(validate(g7));
  // --- real lumen::netred dual-path SIM probe metrics ---
  auto m1=red_metrics(g1);
  CHECK(m1.frames_total==128);CHECK(m1.universes_used==8);
  CHECK(m1.accepted==128);CHECK(m1.routed_universes==8);
  CHECK(m1.duplicates==96);CHECK(m1.gaps==0);CHECK(m1.loop_detected==0);
  CHECK(m1.dropped==0);CHECK(m1.healthy_paths==2);CHECK(m1.degraded_paths==0);
  CHECK(m1.switches==1);CHECK(m1.health_a_pct==81);CHECK(m1.health_b_pct==100);
  CHECK(m1.failovers==1);CHECK(m1.paths_seen==2);
  CHECK(m1.redundancy_ok);CHECK(m1.coverage_pct==100);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.route_name=="redundant");
  auto m3=red_metrics(g3);
  CHECK(m3.universes_used==4);CHECK(m3.accepted==64);CHECK(m3.routed_universes==4);
  CHECK(m3.duplicates==48);CHECK(m3.failovers==1);CHECK(m3.coverage_pct==100);
  CHECK(m3.redundancy_ok);CHECK(m3.healthy_paths==2);
  auto m4=red_metrics(g4);
  CHECK(m4.accepted==60);CHECK(m4.dropped==4);CHECK(m4.gaps==4);
  CHECK(m4.coverage_pct==94);
  CHECK(m4.violations.find("lost-present")!=std::string::npos);
  auto m2=red_metrics(g2);
  CHECK(m2.universes_used==2);CHECK(m2.accepted==8);CHECK(m2.duplicates==0);
  Profile noPath=g1;noPath.paths=0;
  CHECK(red_metrics(noPath).violations.find("no-path")!=std::string::npos);
  CHECK(!red_metrics(noPath).within_budget);
  Profile onePath=g1;onePath.paths=1;
  CHECK(red_metrics(onePath).violations.find("single-path")!=std::string::npos);
  CHECK(red_metrics(onePath).healthy_paths==1);
  Profile noFo=g1;noFo.allow_failover=0;
  CHECK(red_metrics(noFo).failovers==0);
  Profile tiny=g1;tiny.duplicate_budget=1;
  CHECK(red_metrics(tiny).violations.find("duplicates-over-budget")!=std::string::npos);
  Profile zeroB=g1;zeroB.duplicate_budget=0;
  CHECK(red_metrics(zeroB).violations.find("duplicate-budget-zero")!=std::string::npos);
  Profile win=g1;win.dedupe_window=2;
  CHECK(!red_metrics(win).redundancy_ok);
  CHECK(red_metrics(win).violations.find("dedupe-window-over")!=std::string::npos);
  // determinism + only-a vs redundant checksum/loss differ (sim really runs)
  CHECK(red_metrics(g1).checksum==m1.checksum);
  Profile onlyA=g1;onlyA.policy="only-a";
  CHECK(red_metrics(onlyA).checksum!=m1.checksum);
  CHECK(red_metrics(onlyA).accepted==96);CHECK(red_metrics(onlyA).dropped==32);
  CHECK(red_metrics(onlyA).coverage_pct==75);
  Profile dedupe=g1;dedupe.scope="dedupe";
  CHECK(red_metrics(dedupe).accepted==64);CHECK(red_metrics(dedupe).duplicates==64);
  CHECK(red_metrics(dedupe).failovers==0);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.policy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.universes=17;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_ticks=33;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("netred-concert-redundant")!=nullptr);
  CHECK(r.find("netred-theatre-failover")->locked);
  CHECK(stats(*r.find("netred-concert-redundant")).stageable);
  CHECK(stats(*r.find("netred-broadcast-manual")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="netred-test";q.name="Test Redundancy";
  CHECK(r.upsert(q,&err));CHECK(r.find("netred-test")!=nullptr);
  CHECK(r.duplicate("netred-test","netred-test2",&err));
  CHECK(!r.duplicate("netred-test","netred-test2",&err));
  CHECK(r.rename("netred-test2","Rinominato",&err));
  CHECK(r.move("netred-test2",-1,&err));
  CHECK(r.set_favorite("netred-test2",true,&err));
  CHECK(r.set_note("netred-test2","nota",&err));
  CHECK(r.set_locked("netred-test2",true,&err));
  CHECK(!r.remove("netred-test2",&err));
  CHECK(!r.rename("netred-test2","X",&err));
  Profile lockedEdit=*r.find("netred-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("netred-test2",false,&err));
  CHECK(r.remove("netred-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"netred-concert-redundant","netred-theatre-failover","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"netred-concert-redundant"},"universes","",2);
  CHECK(br.changed==1);CHECK(r.find("netred-concert-redundant")->universes==10);
  br=r.batch({"netred-concert-redundant"},"universes","",99);
  CHECK(r.find("netred-concert-redundant")->universes==16);  // clamped
  br=r.batch({"netred-concert-redundant"},"policy","only-a",0);
  CHECK(br.changed==1);CHECK(r.find("netred-concert-redundant")->policy=="only-a");
  br=r.batch({"netred-concert-redundant"},"policy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"netred-concert-redundant"},"auto-preference","",0);
  CHECK(r.find("netred-concert-redundant")->auto_preference==0);
  br=r.batch({"netred-concert-redundant"},"allow-failover","",0);
  CHECK(r.find("netred-concert-redundant")->allow_failover==0);
  for(const char* op:{"accept-target","loss-tolerance","event-history",
      "confidence-floor","paths","probe-ticks","sim-budget",
      "duplicate-budget","hysteresis","fault-steps","dedupe-window","confidence",
      "drop-cap-pct","holdoff","sample","min-headroom","drop-cap"})
    CHECK(r.batch({"netred-test"},op,"",1).changed<=1);
  br=r.batch({"netred-test"},"scope","mixed",0);
  CHECK(r.find("netred-test")->scope=="mixed");
  br=r.batch({"netred-test"},"purpose","club",0);
  CHECK(r.find("netred-test")->purpose=="club");
  br=r.batch({"netred-test"},"prefix-name","[T] ",0);
  CHECK(r.find("netred-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"netred-test"},"remove-tag","concert",0);
  CHECK(br.changed==1);
  // search/filter/sort
  CHECK(!r.search("concert",0,false,"",false,false).empty());
  CHECK(r.search("zzz-no-match",0,false,"",false,false).empty());
  CHECK(!r.search("",6,true,"",false,false).empty());
  CHECK(!r.search("",0,false,"",true,false).empty());
  CHECK(!r.search("",0,false,"",false,true).empty());
  // diagnostics + report formats
  Profile diag=g1;diag.id="netred-diag";diag.name="Diag";diag.paths=0;
  diag.description="";diag.tags={};diag.confidence_pct=10;
  CHECK(r.upsert(diag,&err));
  CHECK(!r.diagnostics().empty());
  CHECK(r.remove("netred-diag",&err));
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,purpose,policy,scope")!=std::string::npos);
  CHECK(r.report(2).find("S24.06")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-NETREDDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-NETREDDEPTH-1\nP|netred-v1|V1|concert|redundant|full|4|80|18|4|35|2\nEND\n",&err));
  CHECK(r3.find("netred-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_policy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_policy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="netred-theatre-failover";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_policy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("netred-theatre-failover")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("netred-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","netred-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","netred-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));
  CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","solo a dedupe",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("coverage")!=std::string::npos);
  CHECK(r.preview(*prop).find("healthyPaths")!=std::string::npos);
  CHECK(r.explain(*prop).find("SIM")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","solo a dedupe",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.accept_target_pct>prop->profile.accept_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("netred-concert-redundant",&err));
  CHECK(fresh.staged_intent().find("intent:netred:")!=std::string::npos);
  fresh.batch({"netred-concert-redundant"},"paths","",-1);
  CHECK(!fresh.stage_intent("netred-concert-redundant",&err));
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
      Profile base=generate("concerto tour ridondante completo chiedimi","concert");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="netred-"+std::to_string(i);qq.name="Netred "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","solo a dedupe",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club solo a dedupe","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("netred-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"probe-ticks","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("netreddepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

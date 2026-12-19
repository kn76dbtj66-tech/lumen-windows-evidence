// S24.02 sacnrxdepth tests: sACN receive registry + real lumen::sacnrx
// probe (synthetic E1.31 packets, priority/HTP merge, sequence
// duplicate/OOO/missing, malformed, expire). No socket/multicast,
// TX OFF, stage intent only, physical output never inferred.
#include "lumen/sacnrxdepth/sacnrxdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::sacnrxdepth;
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
  auto g1=generate("concerto tour sacn htp completo 3 sorgenti, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.policy=="htp");
  CHECK(g1.scope=="full");CHECK(g1.sources==3);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club sacn priorita sequenza rapido","club");
  CHECK(g2.policy=="priority");CHECK(g2.scope=="sequence");CHECK(validate(g2));
  auto g3=generate("spettacolo teatrale sacn monitor merge preciso accurato","theatre");
  CHECK(g3.policy=="monitor");CHECK(g3.accept_target_pct==90);
  CHECK(g3.loss_tolerance_pct==10);CHECK(g3.strict_sequence==1);
  CHECK(validate(g3));
  auto g4=generate("broadcast studio sacn rigoroso strict misto controllo sequenza","broadcast");
  CHECK(g4.policy=="strict");CHECK(g4.scope=="mixed");CHECK(validate(g4));
  auto g5=generate("trasmetti sacn out invia dmx output fisico","custom");
  CHECK(g5.output_enabled==0);CHECK(g5.policy=="monitor");
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("sacn htp senza scadenza 8 universi 12 frame","custom");
  CHECK(g6.policy=="htp");CHECK(g6.allow_expire==0);CHECK(g6.expire_steps==0);
  CHECK(g6.universes==8);CHECK(g6.probe_frames==12);CHECK(validate(g6));
  auto g7=generate("sacn misto mixed delicato","custom");
  CHECK(g7.scope=="mixed");CHECK(validate(g7));
  // --- real lumen::sacnrx E1.31 receive probe metrics ---
  auto m1=rx_metrics(g1);
  CHECK(m1.datagrams_total==77);CHECK(m1.universes_used==4);
  CHECK(m1.applied==73);CHECK(m1.merged_universes==4);
  CHECK(m1.duplicates==1);CHECK(m1.out_of_order==1);CHECK(m1.malformed==2);
  CHECK(m1.dropped==4);CHECK(m1.winning_sources==12);CHECK(m1.lower_priority==0);
  CHECK(m1.missing_sequences==2);CHECK(m1.winning_priority==100);
  CHECK(m1.expired_sources==12);CHECK(m1.sources_seen==12);
  CHECK(m1.merge_ok);CHECK(m1.coverage_pct==100);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.merge_name=="htp");
  auto m4=rx_metrics(g4);
  CHECK(m4.universes_used==2);CHECK(m4.applied==25);CHECK(m4.merged_universes==2);
  CHECK(m4.coverage_pct==100);CHECK(m4.merge_ok);
  CHECK(m4.winning_sources==2);CHECK(m4.lower_priority==2);
  CHECK(m4.violations.find("dropped-present")!=std::string::npos);
  auto m2=rx_metrics(g2);
  CHECK(m2.universes_used==1);CHECK(m2.applied==4);CHECK(m2.winning_sources==1);
  Profile noSrc=g1;noSrc.sources=0;
  CHECK(rx_metrics(noSrc).violations.find("no-source")!=std::string::npos);
  CHECK(!rx_metrics(noSrc).within_budget);
  Profile noExp=g1;noExp.allow_expire=0;
  CHECK(rx_metrics(noExp).expired_sources==0);
  Profile tiny=g1;tiny.malformed_budget=1;
  CHECK(rx_metrics(tiny).violations.find("malformed-over-budget")!=std::string::npos);
  Profile zeroB=g1;zeroB.malformed_budget=0;
  CHECK(rx_metrics(zeroB).violations.find("malformed-budget-zero")!=std::string::npos);
  Profile cap=g1;cap.receiver_cache=2;
  CHECK(!rx_metrics(cap).merge_ok);
  CHECK(rx_metrics(cap).violations.find("merge-incomplete")!=std::string::npos);
  // determinism + HTP vs priority checksum differs (merge really runs)
  CHECK(rx_metrics(g1).checksum==m1.checksum);
  Profile prio=g1;prio.policy="priority";
  CHECK(rx_metrics(prio).checksum!=m1.checksum);
  CHECK(rx_metrics(prio).winning_sources==4);
  CHECK(rx_metrics(prio).lower_priority==8);
  Profile share=g1;share.base_priority=10;
  CHECK(rx_metrics(share).checksum!=m1.checksum);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.policy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.universes=17;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_frames=33;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("sacnrx-concert-htp")!=nullptr);
  CHECK(r.find("sacnrx-theatre-monitor")->locked);
  CHECK(stats(*r.find("sacnrx-concert-htp")).stageable);
  CHECK(stats(*r.find("sacnrx-broadcast-strict")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="sacnrx-test";q.name="Test Receive";
  CHECK(r.upsert(q,&err));CHECK(r.find("sacnrx-test")!=nullptr);
  CHECK(r.duplicate("sacnrx-test","sacnrx-test2",&err));
  CHECK(!r.duplicate("sacnrx-test","sacnrx-test2",&err));
  CHECK(r.rename("sacnrx-test2","Rinominato",&err));
  CHECK(r.move("sacnrx-test2",-1,&err));
  CHECK(r.set_favorite("sacnrx-test2",true,&err));
  CHECK(r.set_note("sacnrx-test2","nota",&err));
  CHECK(r.set_locked("sacnrx-test2",true,&err));
  CHECK(!r.remove("sacnrx-test2",&err));
  CHECK(!r.rename("sacnrx-test2","X",&err));
  Profile lockedEdit=*r.find("sacnrx-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("sacnrx-test2",false,&err));
  CHECK(r.remove("sacnrx-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"sacnrx-concert-htp","sacnrx-theatre-monitor","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"sacnrx-concert-htp"},"universes","",2);
  CHECK(br.changed==1);CHECK(r.find("sacnrx-concert-htp")->universes==6);
  br=r.batch({"sacnrx-concert-htp"},"universes","",99);
  CHECK(r.find("sacnrx-concert-htp")->universes==16);  // clamped
  br=r.batch({"sacnrx-concert-htp"},"policy","priority",0);
  CHECK(br.changed==1);CHECK(r.find("sacnrx-concert-htp")->policy=="priority");
  br=r.batch({"sacnrx-concert-htp"},"policy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"sacnrx-concert-htp"},"strict-sequence","",0);
  CHECK(r.find("sacnrx-concert-htp")->strict_sequence==0);
  br=r.batch({"sacnrx-concert-htp"},"allow-expire","",0);
  CHECK(r.find("sacnrx-concert-htp")->allow_expire==0);
  for(const char* op:{"accept-target","loss-tolerance","event-history",
      "confidence-floor","sources","probe-frames","ingest-budget",
      "malformed-budget","base-priority","expire-steps","receiver-cache","confidence",
      "drop-cap-pct","source-timeout","sample","min-headroom","drop-cap"})
    CHECK(r.batch({"sacnrx-test"},op,"",1).changed<=1);
  br=r.batch({"sacnrx-test"},"scope","mixed",0);
  CHECK(r.find("sacnrx-test")->scope=="mixed");
  br=r.batch({"sacnrx-test"},"purpose","club",0);
  CHECK(r.find("sacnrx-test")->purpose=="club");
  br=r.batch({"sacnrx-test"},"prefix-name","[T] ",0);
  CHECK(r.find("sacnrx-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"sacnrx-test"},"remove-tag","concert",0);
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
  CHECK(r.report(2).find("S24.02")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-SACNRXDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-SACNRXDEPTH-1\nP|sacnrx-v1|V1|concert|htp|full|4|80|18|4|35|2\nEND\n",&err));
  CHECK(r3.find("sacnrx-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_policy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_policy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="sacnrx-theatre-monitor";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_policy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("sacnrx-theatre-monitor")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("sacnrx-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","sacnrx-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","sacnrx-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));
  CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","sacn priorita sequenza",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("coverage")!=std::string::npos);
  CHECK(r.preview(*prop).find("winningSources")!=std::string::npos);
  CHECK(r.explain(*prop).find("sintetico")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","sacn priorita sequenza",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.accept_target_pct>prop->profile.accept_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("sacnrx-concert-htp",&err));
  CHECK(fresh.staged_intent().find("intent:sacnrx:")!=std::string::npos);
  fresh.batch({"sacnrx-concert-htp"},"drop-cap","",-4);
  CHECK(!fresh.stage_intent("sacnrx-concert-htp",&err));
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
      Profile base=generate("concerto tour htp completo chiedimi","concert");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="sacnrx-"+std::to_string(i);qq.name="Sacnrx "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","sacn priorita",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club sacn priorita sequenza","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("sacnrx-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"probe-frames","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("sacnrxdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

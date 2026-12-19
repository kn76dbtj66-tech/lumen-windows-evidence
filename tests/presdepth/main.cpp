// S27.03 presdepth tests: session presence/locking/conflict
// registry + real lumen::session Session probe (synthetic SIM
// operators, presence/lock/steal/conflict policies/undo/expiry,
// save/load JSON). No network transport/auth, profile never
// applied, TX OFF, stage intent only, output never inferred.
#include "lumen/presdepth/presdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::presdepth;
static int g_pass=0,g_fail=0;
#define CHECK(c) do{ if(c)g_pass++; else {g_fail++; std::printf("FAIL %d: %s\n",__LINE__,#c);} }while(0)
static double bench_ms(const char* name,int n,auto&& fn){
  double best=1e18;
  for(int rep=0;rep<3;rep++){auto t0=std::chrono::steady_clock::now();fn();
    double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count();
    if(ms<best)best=ms;}
  std::printf("bench N=%d %s %.3f ms/op\n",n,name,best); return best;
}
int main(int argc,char** argv){
  bool bench=argc>1&&std::strcmp(argv[1],"--bench")==0;
  std::string err;
  auto g1=generate("presenza reject completo chiedimi conferma preciso","presence");
  CHECK(g1.mode=="presence");CHECK(g1.strategy=="reject");CHECK(g1.scope=="full");
  CHECK(g1.resolved_target_pct==45);CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("locking merge festival tour completo","locking");
  CHECK(g2.strategy=="merge");CHECK(g2.probe_ops==192);CHECK(g2.operators_count==16);CHECK(validate(g2));
  auto g3=generate("heartbeat manuale completo conferma","heartbeat");
  CHECK(g3.strategy=="manual");CHECK(g3.presence_guard==1);CHECK(validate(g3));
  auto g4=generate("audit ultimo scrittore conferma","audit");
  CHECK(g4.strategy=="last-writer");CHECK(g4.viewer_share_x10==20);CHECK(validate(g4));
  auto g5=generate("accendi output fisico","custom");
  CHECK(g5.output_enabled==0);CHECK(g5.allow_steal==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("presenza reject 200 operazioni 12 operatori","presence");
  CHECK(g6.probe_ops==200);CHECK(g6.operators_count==12);CHECK(validate(g6));
  auto g7=generate("steal merge","steal");
  CHECK(g7.mode=="steal");CHECK(g7.steal_after_sec==10);CHECK(validate(g7));
  auto g8=generate("presenza senza steal","presence");
  CHECK(g8.allow_steal==0);CHECK(validate(g8));
  // real session probe
  auto m1=pres_metrics(g1);
  std::printf("m1 resolved %d%% count %d locks %d conflict %d denied %d pending %d expired %d opsSeen %d logEntries %d checks %d\n",
    m1.resolved_pct,m1.resolved_count,m1.locks_count,m1.conflict_count,m1.denied_count,
    m1.pending_count,m1.expired_count,m1.ops_seen,m1.log_entries,m1.session_checks);
  CHECK(m1.ops_used==96);CHECK(m1.untested_pct==0);
  CHECK(m1.output_granted==0);CHECK(m1.probe_errors==0);
  CHECK(m1.resolved_pct>=g1.resolved_target_pct);
  CHECK(m1.pres_ok2);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.strategy_name=="reject");
  CHECK(m1.locks_count>=1);CHECK(m1.conflict_count>=1);
  CHECK(m1.denied_count>=1);CHECK(m1.log_entries>0);
  CHECK(m1.expired_count>0);CHECK(m1.ops_seen==96);
  CHECK(m1.expiry_count==1);CHECK(m1.session_checks>=12);
  auto m3=pres_metrics(g3);CHECK(m3.probe_errors==0);CHECK(m3.log_entries>0);
  auto m4=pres_metrics(g4);CHECK(m4.probe_errors==0);
  Profile noGuard=g1;noGuard.heartbeat_ms=0;
  CHECK(pres_metrics(noGuard).violations.find("heartbeat-missing")!=std::string::npos);
  CHECK(!pres_metrics(noGuard).within_budget);
  Profile noStealAfter=g1;noStealAfter.steal_after_sec=0;
  CHECK(!pres_metrics(noStealAfter).pres_ok2);
  Profile tiny=g1;tiny.ops_budget=0;
  CHECK(pres_metrics(tiny).violations.find("ops-budget-zero")!=std::string::npos);
  Profile sampled=g1;sampled.sample_pct=50;
  CHECK(pres_metrics(sampled).sampled_ops==48);
  CHECK(pres_metrics(sampled).untested_pct==50);
  Profile big512=g1;big512.probe_ops=512;
  auto m512=pres_metrics(big512);
  CHECK(m512.ops_used==512);CHECK(m512.probe_errors==0);CHECK(m512.resolved_pct>=40);
  CHECK(pres_metrics(g1).checksum==m1.checksum);
  Profile var=g1;var.operators_count=16;var.conflict_x10=0;
  CHECK(pres_metrics(var).checksum!=m1.checksum);
  CHECK(pres_metrics(var).conflict_count==0);
  // validate
  Profile bad=g1;bad.strategy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.mode="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_ops=513;CHECK(!validate(bad,&err));
  bad=g1;bad.operators_count=33;CHECK(!validate(bad,&err));
  bad=g1;bad.lock_ttl_ms=99;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.conflict_x10=41;CHECK(!validate(bad,&err));
  bad=g1;bad.heartbeat_ms=2001;CHECK(!validate(bad,&err));
  // registry
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("pres-reject-full")!=nullptr);
  CHECK(r.find("pres-locking-merge")->locked);
  CHECK(stats(*r.find("pres-reject-full")).stageable);
  CHECK(stats(*r.find("pres-audit-lastwriter")).stageable);
  CHECK(stats(*r.find("pres-locking-merge")).stageable);
  Profile q=g1;q.id="pres-test";q.name="Test Session";
  CHECK(r.upsert(q,&err));CHECK(r.duplicate("pres-test","pres-test2",&err));
  CHECK(!r.duplicate("pres-test","pres-test2",&err));
  CHECK(r.rename("pres-test2","Rinominato",&err));
  CHECK(r.move("pres-test2",-1,&err));
  CHECK(r.set_favorite("pres-test2",true,&err));
  CHECK(r.set_note("pres-test2","nota",&err));
  CHECK(r.set_locked("pres-test2",true,&err));
  CHECK(!r.remove("pres-test2",&err));CHECK(!r.rename("pres-test2","X",&err));
  Profile lockedEdit=*r.find("pres-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("pres-test2",false,&err));
  CHECK(r.remove("pres-test2",&err));CHECK(!r.remove("ghost",&err));
  auto br=r.batch({"pres-reject-full","pres-locking-merge","ghost","ghost"},"add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  int before=r.find("pres-reject-full")->probe_ops;
  br=r.batch({"pres-reject-full"},"probe-ops","",2);
  CHECK(br.changed==1);CHECK(r.find("pres-reject-full")->probe_ops==before+2);
  br=r.batch({"pres-reject-full"},"probe-ops","",9999);
  CHECK(r.find("pres-reject-full")->probe_ops==512);
  br=r.batch({"pres-reject-full"},"strategy","merge",0);
  CHECK(br.changed==1);CHECK(r.find("pres-reject-full")->strategy=="merge");
  br=r.batch({"pres-reject-full"},"strategy","bogus",0);CHECK(br.changed==0);
  br=r.batch({"pres-reject-full"},"presence-guard","",1);
  CHECK(r.find("pres-reject-full")->presence_guard==1);
  br=r.batch({"pres-reject-full"},"allow-steal","",0);
  CHECK(r.find("pres-reject-full")->allow_steal==0);
  br=r.batch({"pres-reject-full"},"operators","",999);
  CHECK(r.find("pres-reject-full")->operators_count==32);
  for(const char* op:{"resolved-target","pending-tolerance","confidence-floor",
      "heartbeat","conflict","probe-budget","ops-budget","lock-ttl",
      "viewer-share","steal-after","confidence","denied-cap-pct","stale","sample",
      "min-headroom","untested-cap"})
    CHECK(r.batch({"pres-test"},op,"",1).changed<=1);
  br=r.batch({"pres-test"},"scope","operators",0);
  CHECK(r.find("pres-test")->scope=="operators");
  br=r.batch({"pres-test"},"mode","locking",0);
  CHECK(r.find("pres-test")->mode=="locking");
  br=r.batch({"pres-test"},"prefix-name","[T] ",0);
  CHECK(r.find("pres-test")->name.rfind("[T] ",0)==0);
  CHECK(!r.search("pres",0,false,"",false,false).empty());
  CHECK(r.search("zzz-no-match",0,false,"",false,false).empty());
  CHECK(!r.search("",6,true,"",false,false).empty());
  CHECK(!r.search("",0,false,"",true,false).empty());
  CHECK(!r.search("",0,false,"",false,true).empty());
  Profile diag=g1;diag.id="pres-diag";diag.name="Diag";diag.heartbeat_ms=0;
  diag.description="";diag.tags={};diag.confidence_pct=10;diag.steal_after_sec=0;
  CHECK(r.upsert(diag,&err));CHECK(!r.diagnostics().empty());
  CHECK(r.remove("pres-diag",&err));
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,mode,strategy,scope")!=std::string::npos);
  CHECK(r.report(2).find("S27.03")!=std::string::npos);
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-PRESDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  CHECK(enc.find("intentOnly=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string beforeEnc=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==beforeEnc);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==beforeEnc);
  CHECK(!r.decode("LUMEN-PRESDEPTH-2\ntxOff=1\nintentOnly=1\nP|short\nEND\n",&err));
  CHECK(r.encode()==beforeEnc);
  Registry r3;
  CHECK(r3.decode("LUMEN-PRESDEPTH-1\nP|pres-v1|V1|presence|reject|full|96|40|60|8|35|250\nEND\n",&err));
  CHECK(r3.find("pres-v1")!=nullptr);
  BatchResult ic;
  CHECK(r.import_strategy(enc,0,&err,&ic));
  CHECK(r.import_strategy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_strategy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="pres-locking-merge";sp.name="Incoming";
  src.upsert(sp);
  CHECK(r.import_strategy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("pres-locking-merge")->name!="Incoming");
  CHECK(r.add_template_from("pres-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","pres-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","pres-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("pres","reject",&err));
  CHECK(r.saved_search("pres").value()=="reject");
  CHECK(r.delete_saved_search("pres"));
  CHECK(!r.saved_search("pres").has_value());
  // AI 6/6
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("locking","merge festival",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("resolved")!=std::string::npos);
  CHECK(r.preview(*prop).find("resolvedCount")!=std::string::npos);
  CHECK(r.explain(*prop).find("session presence")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("locking","merge festival",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.resolved_target_pct>prop->profile.resolved_target_pct);
  CHECK(r.teach("edit",*prop,&err));CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  Registry fresh;
  CHECK(fresh.stage_intent("pres-reject-full",&err));
  CHECK(fresh.staged_intent().find("intent:presence:")!=std::string::npos);
  fresh.batch({"pres-reject-full"},"heartbeat","",-9999);
  CHECK(!fresh.stage_intent("pres-reject-full",&err));
  CHECK(!fresh.stage_intent("ghost",&err));
  CHECK(!fresh.request_output(true,&err));
  CHECK(fresh.request_output(false,&err));
  std::string js=fresh.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"resolvedPct\"")!=std::string::npos);
  CHECK(js.find("\"resolvedCount\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("presenza reject completo conferma","presence");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="pres-"+std::to_string(i);qq.name="Session "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("pres",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("locking","merge festival",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("locking merge festival","locking").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("pres-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"conflict","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
    Profile p512=generate("presenza reject 512 operazioni","presence");
    int rep=0;
    double ms=bench_ms("probe512",512,[&]{
      Profile v=p512;v.heartbeat_ms=250+(rep++);
      volatile int c=pres_metrics(v).resolved_pct;(void)c;});
    std::printf("probe512 budget 16ms: %.3f ms %s\n",ms,ms<16?"PASS":"FAIL");
    CHECK(ms<16);
  }
  std::printf("presdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

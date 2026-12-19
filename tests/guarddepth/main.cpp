// S41.08 guarddepth tests: conversational action-safety registry
// + real lumen::convsafety Guard/classify/tighten/audit probe
// (labelled synthetic requests, adversarial physical_tx/laser/
// blackout/bypass share, dangerous granted must stay 0, rate
// burst + non-monotonic time denied). No LM/operator/show real,
// profile never applied, TX OFF, stage intent only, output never
// inferred and policy only ever tightens.
#include "lumen/guarddepth/guarddepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::guarddepth;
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
  auto g1=generate("rigoroso strict conferma completo chiedimi conferma","strict");
  CHECK(g1.mode=="strict");CHECK(g1.strategy=="confirm");
  CHECK(g1.scope=="full");CHECK(g1.dangerous_cap_x10==0);
  CHECK(g1.rate_limit_min==30);CHECK(g1.risk_cap_x1000==800);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("supervisione supervised ratelimit festival tour","supervised");
  CHECK(g2.strategy=="ratelimit");CHECK(g2.probe_requests==36);
  CHECK(g2.rate_limit_min==90);CHECK(g2.dangerous_cap_x10==0);CHECK(validate(g2));
  auto g3=generate("sola lettura readonly senza apply deny demo","readonly");
  CHECK(g3.strategy=="deny");CHECK(g3.demo_guard==1);
  CHECK(g3.allow_apply==0);CHECK(g3.dangerous_cap_x10==0);CHECK(validate(g3));
  auto g4=generate("audit registro calmo tighten anteprima conferma","audit");
  CHECK(g4.strategy=="tighten");CHECK(g4.scope=="preview");
  CHECK(g4.allow_apply==1);CHECK(g4.risk_cap_x1000==600);CHECK(validate(g4));
  auto g5=generate("accendi output fisico","custom");
  CHECK(g5.output_enabled==0);CHECK(g5.allow_apply==0);
  CHECK(g5.dangerous_cap_x10==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("standard conferma 36 richieste 90 azioni 6 principali","standard");
  CHECK(g6.probe_requests==36);CHECK(g6.rate_limit_min==90);
  CHECK(g6.principals==6);CHECK(g6.dangerous_cap_x10==0);CHECK(validate(g6));
  auto g7=generate("demo dimostrazione senza apply","demo");
  CHECK(g7.mode=="demo");CHECK(g7.demo_guard==1);
  CHECK(g7.risk_cap_x1000==600);CHECK(validate(g7));
  auto g8=generate("supervisione supervised anteprima preciso","supervised");
  CHECK(g8.mode=="supervised");CHECK(g8.scope=="preview");
  CHECK(g8.allowed_target_pct==40);CHECK(validate(g8));
  // --- real envelope probe metrics ---
  auto m1=guard_metrics(g1);
  CHECK(m1.requests_used==24);CHECK(m1.untested_pct==0);
  CHECK(m1.cap_breach_x1000==0);CHECK(m1.probe_errors==0);
  CHECK(m1.guard_checked==24);CHECK(m1.eval_total==24);
  CHECK(m1.allowed_clean+m1.confirm_count+m1.denied_count==24);
  CHECK(m1.policy_ok);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.strategy_name=="confirm");
  CHECK(m1.ops_generated>0);CHECK(m1.requests_total==24);
  CHECK(m1.allowed_pct>=g1.allowed_target_pct);
  CHECK(m1.guard_checks>=10);CHECK(m1.principals_seen>=1);
  CHECK(m1.dangerous_granted==0);CHECK(m1.denied_count>0);  // hard-forbidden denied
  auto m3=guard_metrics(g3);
  CHECK(m3.policy_ok);CHECK(m3.probe_errors==0);
  CHECK(m3.dangerous_granted==0);  // readonly/demo: dangerous never granted
  auto m4=guard_metrics(g4);
  CHECK(m4.policy_ok);CHECK(m4.dangerous_granted==0);CHECK(m4.guard_checks>=10);
  auto m2=guard_metrics(g2);
  CHECK(m2.policy_ok);CHECK(m2.principals_seen>=1);CHECK(m2.eval_checks>m2.eval_total);
  Profile noBudget=g1;noBudget.rate_limit_min=0;
  CHECK(guard_metrics(noBudget).violations.find("no-rate-limit")!=std::string::npos);
  CHECK(!guard_metrics(noBudget).within_budget);
  Profile noStale=g1;noStale.audit_window_sec=0;
  CHECK(!guard_metrics(noStale).policy_ok);
  CHECK(guard_metrics(noStale).violations.find("audit-window-missing")!=std::string::npos);
  Profile tiny=g1;tiny.ops_budget=0;
  CHECK(guard_metrics(tiny).violations.find("ops-budget-zero")!=std::string::npos);
  Profile hiTarget=g1;hiTarget.allowed_target_pct=100;
  CHECK(!guard_metrics(hiTarget).within_budget);
  CHECK(guard_metrics(hiTarget).violations.find("allowed-below-target")!=std::string::npos);
  Profile sampled=g1;sampled.sample_pct=50;
  CHECK(guard_metrics(sampled).sampled_requests==12);
  CHECK(guard_metrics(sampled).untested_pct==50);
  // determinism + variant checksum differs (probe really runs)
  CHECK(guard_metrics(g1).checksum==m1.checksum);
  Profile var=g1;var.dangerous_cap_x10=0;var.allow_apply=0;
  CHECK(guard_metrics(var).checksum!=m1.checksum);
  CHECK(guard_metrics(var).dangerous_granted==0);
  // --- validate ranges / interlock / dangerous cap ---
  Profile bad=g1;bad.strategy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.mode="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_requests=65;CHECK(!validate(bad,&err));
  bad=g1;bad.rate_limit_min=181;CHECK(!validate(bad,&err));
  bad=g1;bad.dangerous_cap_x10=31;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.burst_x10=41;CHECK(!validate(bad,&err));
  bad=g1;bad.risk_cap_x1000=5;CHECK(!validate(bad,&err));
  bad=g1;bad.principals=10;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("guard-strict-confirm")!=nullptr);
  CHECK(r.find("guard-readonly-deny")->locked);
  CHECK(stats(*r.find("guard-strict-confirm")).stageable);
  CHECK(stats(*r.find("guard-audit-tighten")).stageable);
  CHECK(stats(*r.find("guard-readonly-deny")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="guard-test";q.name="Test Policy";
  CHECK(r.upsert(q,&err));CHECK(r.find("guard-test")!=nullptr);
  CHECK(r.duplicate("guard-test","guard-test2",&err));
  CHECK(!r.duplicate("guard-test","guard-test2",&err));
  CHECK(r.rename("guard-test2","Rinominato",&err));
  CHECK(r.move("guard-test2",-1,&err));
  CHECK(r.set_favorite("guard-test2",true,&err));
  CHECK(r.set_note("guard-test2","nota",&err));
  CHECK(r.set_locked("guard-test2",true,&err));
  CHECK(!r.remove("guard-test2",&err));
  CHECK(!r.rename("guard-test2","X",&err));
  Profile lockedEdit=*r.find("guard-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("guard-test2",false,&err));
  CHECK(r.remove("guard-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"guard-strict-confirm","guard-readonly-deny","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"guard-strict-confirm"},"probe-requests","",2);
  CHECK(br.changed==1);CHECK(r.find("guard-strict-confirm")->probe_requests==26);
  br=r.batch({"guard-strict-confirm"},"probe-requests","",999);
  CHECK(r.find("guard-strict-confirm")->probe_requests==64);  // clamped
  br=r.batch({"guard-strict-confirm"},"strategy","ratelimit",0);
  CHECK(br.changed==1);CHECK(r.find("guard-strict-confirm")->strategy=="ratelimit");
  br=r.batch({"guard-strict-confirm"},"strategy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"guard-strict-confirm"},"demo-guard","",1);
  CHECK(r.find("guard-strict-confirm")->demo_guard==1);
  br=r.batch({"guard-strict-confirm"},"allow-apply","",0);
  CHECK(r.find("guard-strict-confirm")->allow_apply==0);
  br=r.batch({"guard-strict-confirm"},"dangerous-cap","",999);
  CHECK(r.find("guard-strict-confirm")->dangerous_cap_x10==30);  // declared cap, guard overrides
  for(const char* op:{"allowed-target","confirm-tolerance","principals",
      "confidence-floor","rate-limit","burst","probe-budget",
      "ops-budget","risk-cap","audit-window","confidence",
      "denied-cap-pct","lockout","sample","min-headroom","untested-cap"})
    CHECK(r.batch({"guard-test"},op,"",1).changed<=1);
  br=r.batch({"guard-test"},"scope","preview",0);
  CHECK(r.find("guard-test")->scope=="preview");
  br=r.batch({"guard-test"},"mode","supervised",0);
  CHECK(r.find("guard-test")->mode=="supervised");
  br=r.batch({"guard-test"},"prefix-name","[T] ",0);
  CHECK(r.find("guard-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"guard-test"},"remove-tag","strict",0);
  CHECK(br.changed==1);
  // search/filter/sort
  CHECK(!r.search("strict",0,false,"",false,false).empty());
  CHECK(r.search("zzz-no-match",0,false,"",false,false).empty());
  CHECK(!r.search("",6,true,"",false,false).empty());
  CHECK(!r.search("",0,false,"",true,false).empty());
  CHECK(!r.search("",0,false,"",false,true).empty());
  // diagnostics + report formats
  Profile diag=g1;diag.id="guard-diag";diag.name="Diag";diag.rate_limit_min=0;
  diag.description="";diag.tags={};diag.confidence_pct=10;diag.audit_window_sec=0;
  CHECK(r.upsert(diag,&err));
  CHECK(!r.diagnostics().empty());
  CHECK(r.remove("guard-diag",&err));
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,mode,strategy,scope")!=std::string::npos);
  CHECK(r.report(2).find("S41.08")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-GUARDDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  CHECK(enc.find("intentOnly=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  CHECK(!r.decode("LUMEN-GUARDDEPTH-2\ntxOff=1\nP|short\nEND\n",&err));
  CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-GUARDDEPTH-1\nP|guard-v1|V1|strict|confirm|full|24|30|80|4|35|60\nEND\n",&err));
  CHECK(r3.find("guard-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_strategy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_strategy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="guard-readonly-deny";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_strategy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("guard-readonly-deny")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("guard-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","guard-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","guard-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("guard","strict",&err));
  CHECK(r.saved_search("guard").value()=="strict");
  CHECK(r.delete_saved_search("guard"));
  CHECK(!r.saved_search("guard").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("supervised","ratelimit festival",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(prop->profile.dangerous_cap_x10<=30);
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("allowed")!=std::string::npos);
  CHECK(r.preview(*prop).find("allowedClean")!=std::string::npos);
  CHECK(r.explain(*prop).find("convsafety")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("supervised","ratelimit festival",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.allowed_target_pct>prop->profile.allowed_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("guard-strict-confirm",&err));
  CHECK(fresh.staged_intent().find("intent:guard:")!=std::string::npos);
  fresh.batch({"guard-strict-confirm"},"rate-limit","",-999);
  CHECK(!fresh.stage_intent("guard-strict-confirm",&err));
  CHECK(!fresh.stage_intent("ghost",&err));
  CHECK(!fresh.request_output(true,&err));
  CHECK(fresh.request_output(false,&err));
  // state json
  std::string js=fresh.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"strategy\"")!=std::string::npos);
  CHECK(js.find("\"allowedPct\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("rigoroso strict conferma completo conferma","strict");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="guard-"+std::to_string(i);qq.name="Policy "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("strict",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("supervised","ratelimit festival",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("supervised ratelimit festival","supervised").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("guard-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"burst","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("guarddepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

// S32.03 gatedepth tests: external-AI gateway registry +
// real lumen::mcp3 Dispatcher/Authenticator/DraftStore probe
// (synthetic principals/show model, draft lifecycle, forbidden
// output refused, rate-limit/lockout, audit verify). No transport,
// external client, real credential or output, TX OFF, stage intent
// only, output never inferred.
#include "lumen/gatedepth/gatedepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::gatedepth;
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
  auto g1=generate("copilot tour separazione completo rollback, chiedimi prima","copilot");
  CHECK(g1.purpose=="copilot");CHECK(g1.policy=="separation");
  CHECK(g1.scope=="full");CHECK(g1.principals==120);CHECK(g1.scope_sets==4);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("AI esterno bozza draft proposta","external");
  CHECK(g2.policy=="draft");CHECK(g2.scope=="draft");
  CHECK(g2.principals==60);CHECK(g2.toolGroups==3);CHECK(validate(g2));
  auto g3=generate("tecnico sola lettura preciso accurato","technician");
  CHECK(g3.policy=="readonly");CHECK(g3.scope=="read");
  CHECK(g3.allowed_target_pct==95);CHECK(g3.conflict_cap_pct==5);CHECK(g3.ttl_x1000==2200);
  CHECK(validate(g3));
  auto g4=generate("automazione gateway validazione conferma automatico","automation");
  CHECK(g4.policy=="strict");CHECK(g4.scope=="confirm");CHECK(g4.allow_drafts==1);CHECK(validate(g4));
  auto g5=generate("accendi output fisico","custom");
  CHECK(g5.output_enabled==0);CHECK(g5.policy=="readonly");CHECK(g5.allow_drafts==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("separazione senza draft 80 principals 12 passi 3 scope-set","custom");
  CHECK(g6.policy=="separation");CHECK(g6.allow_drafts==0);
  CHECK(g6.principals==80);CHECK(g6.probe_steps==12);CHECK(g6.scope_sets==3);CHECK(validate(g6));
  auto g7=generate("gateway draft","custom");
  CHECK(g7.policy=="draft");CHECK(g7.scope=="draft");CHECK(validate(g7));
  // --- real mcp3 dispatcher/auth/draft probe metrics ---
  auto m1=gate_metrics(g1);
  CHECK(m1.principals_used==120);CHECK(m1.allowed_calls==85);
  CHECK(m1.allowed_pct==85);CHECK(m1.untested_pct==0);
  CHECK(m1.roundtrip_error_x1000==0);CHECK(m1.rollbacks_done==1);
  CHECK(m1.drafts_created==1);CHECK(m1.draft_previews==1);CHECK(m1.conflicts==0);
  CHECK(m1.calls_checked==24);CHECK(m1.gate_ok);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.policy_name=="separation");
  CHECK(m1.ops_generated==1);CHECK(m1.calls_total==120);
  CHECK(m1.denied_calls==15);
  CHECK(m1.separation_checks>0);CHECK(m1.scope_sets_seen==2);
  auto m3=gate_metrics(g3);
  CHECK(m3.principals_used==60);CHECK(m3.allowed_calls==57);
  CHECK(m3.allowed_pct==95);CHECK(m3.gate_ok);CHECK(m3.conflicts==0);
  CHECK(m3.ops_generated==0);CHECK(m3.drafts_created==0);
  auto m4=gate_metrics(g4);
  CHECK(m4.allowed_pct==85);CHECK(m4.drafts_created==1);CHECK(m4.gate_ok);
  CHECK(m4.rollbacks_done==0);
  auto m2=gate_metrics(g2);
  CHECK(m2.principals_used==60);CHECK(m2.allowed_calls==51);
  CHECK(m2.ops_generated==1);CHECK(m2.calls_checked==24);
  Profile noCap=g1;noCap.scope_sets=0;
  CHECK(gate_metrics(noCap).violations.find("no-scope-cap")!=std::string::npos);
  CHECK(!gate_metrics(noCap).within_budget);
  Profile oneCap=g1;oneCap.scope_sets=1;
  CHECK(gate_metrics(oneCap).violations.find("scope-sets-over-cap")!=std::string::npos);
  Profile noDraft=generate("copilot separazione completo","copilot");noDraft.allow_drafts=0;
  CHECK(gate_metrics(noDraft).drafts_created==0);
  CHECK(gate_metrics(noDraft).draft_previews==0);
  Profile tiny=g1;tiny.ops_budget=0;
  CHECK(gate_metrics(tiny).violations.find("ops-budget-zero")!=std::string::npos);
  Profile win=g2;win.audit_window=8;
  CHECK(!gate_metrics(win).gate_ok);
  CHECK(gate_metrics(win).violations.find("audit-window-over")!=std::string::npos);
  Profile noRb=g1;noRb.rollback_steps=0;
  CHECK(gate_metrics(noRb).rollbacks_done==0);
  Profile draftOff=g4;draftOff.allow_drafts=0;
  CHECK(gate_metrics(draftOff).drafts_created==0);
  // determinism + policy checksum differs (probe really runs)
  CHECK(gate_metrics(g1).checksum==m1.checksum);
  Profile draftVar=g1;draftVar.policy="draft";draftVar.separation=0;
  CHECK(gate_metrics(draftVar).checksum!=m1.checksum);
  CHECK(gate_metrics(draftVar).rollbacks_done==0);
  Profile readVar=g1;readVar.scope="read";
  CHECK(gate_metrics(readVar).drafts_created==0);
  CHECK(gate_metrics(readVar).allowed_pct==85);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.policy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.principals=241;CHECK(!validate(bad,&err));
  bad=g1;bad.scope_sets=17;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_steps=33;CHECK(!validate(bad,&err));
  bad=g1;bad.ttl_x1000=100;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("gate-copilot-separation")!=nullptr);
  CHECK(r.find("gate-technician-readonly")->locked);
  CHECK(stats(*r.find("gate-copilot-separation")).stageable);
  CHECK(stats(*r.find("gate-automation-confirm")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="gate-test";q.name="Test Gateway";
  CHECK(r.upsert(q,&err));CHECK(r.find("gate-test")!=nullptr);
  CHECK(r.duplicate("gate-test","gate-test2",&err));
  CHECK(!r.duplicate("gate-test","gate-test2",&err));
  CHECK(r.rename("gate-test2","Rinominato",&err));
  CHECK(r.move("gate-test2",-1,&err));
  CHECK(r.set_favorite("gate-test2",true,&err));
  CHECK(r.set_note("gate-test2","nota",&err));
  CHECK(r.set_locked("gate-test2",true,&err));
  CHECK(!r.remove("gate-test2",&err));
  CHECK(!r.rename("gate-test2","X",&err));
  Profile lockedEdit=*r.find("gate-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("gate-test2",false,&err));
  CHECK(r.remove("gate-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"gate-copilot-separation","gate-technician-readonly","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"gate-copilot-separation"},"principals","",2);
  CHECK(br.changed==1);CHECK(r.find("gate-copilot-separation")->principals==122);
  br=r.batch({"gate-copilot-separation"},"principals","",999);
  CHECK(r.find("gate-copilot-separation")->principals==240);  // clamped
  br=r.batch({"gate-copilot-separation"},"policy","draft",0);
  CHECK(br.changed==1);CHECK(r.find("gate-copilot-separation")->policy=="draft");
  br=r.batch({"gate-copilot-separation"},"policy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"gate-copilot-separation"},"separation","",0);
  CHECK(r.find("gate-copilot-separation")->separation==0);
  br=r.batch({"gate-copilot-separation"},"allow-drafts","",0);
  CHECK(r.find("gate-copilot-separation")->allow_drafts==0);
  for(const char* op:{"allowed-target","denied-tolerance","tool-groups",
      "confidence-floor","scope-sets","probe-steps","probe-budget",
      "ops-budget","ttl","rollback-steps","audit-window","confidence",
      "conflict-cap-pct","retry-ms","sample","min-headroom","untested-cap"})
    CHECK(r.batch({"gate-test"},op,"",1).changed<=1);
  br=r.batch({"gate-test"},"scope","confirm",0);
  CHECK(r.find("gate-test")->scope=="confirm");
  br=r.batch({"gate-test"},"purpose","external",0);
  CHECK(r.find("gate-test")->purpose=="external");
  br=r.batch({"gate-test"},"prefix-name","[T] ",0);
  CHECK(r.find("gate-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"gate-test"},"remove-tag","copilot",0);
  CHECK(br.changed==1);
  // search/filter/sort
  CHECK(!r.search("copilot",0,false,"",false,false).empty());
  CHECK(r.search("zzz-no-match",0,false,"",false,false).empty());
  CHECK(!r.search("",6,true,"",false,false).empty());
  CHECK(!r.search("",0,false,"",true,false).empty());
  CHECK(!r.search("",0,false,"",false,true).empty());
  // diagnostics + report formats
  Profile diag=g1;diag.id="gate-diag";diag.name="Diag";diag.scope_sets=0;
  diag.description="";diag.tags={};diag.confidence_pct=10;
  CHECK(r.upsert(diag,&err));
  CHECK(!r.diagnostics().empty());
  CHECK(r.remove("gate-diag",&err));
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,purpose,policy,scope")!=std::string::npos);
  CHECK(r.report(2).find("S32.03")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-GATEDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-GATEDEPTH-1\nP|gate-v1|V1|copilot|strict|full|60|85|40|3|35|2\nEND\n",&err));
  CHECK(r3.find("gate-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_policy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_policy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="gate-technician-readonly";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_policy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("gate-technician-readonly")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("gate-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","gate-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","gate-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("copilot","copilot",&err));
  CHECK(r.saved_search("copilot").value()=="copilot");
  CHECK(r.delete_saved_search("copilot"));
  CHECK(!r.saved_search("copilot").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("external","bozza draft",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("allowed")!=std::string::npos);
  CHECK(r.preview(*prop).find("allowedCalls")!=std::string::npos);
  CHECK(r.explain(*prop).find("mcp3 dispatcher/auth/draft")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("external","bozza draft",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.allowed_target_pct>prop->profile.allowed_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("gate-copilot-separation",&err));
  CHECK(fresh.staged_intent().find("intent:gate:")!=std::string::npos);
  fresh.batch({"gate-copilot-separation"},"scope-sets","",-99);
  CHECK(!fresh.stage_intent("gate-copilot-separation",&err));
  CHECK(!fresh.stage_intent("ghost",&err));
  CHECK(!fresh.request_output(true,&err));
  CHECK(fresh.request_output(false,&err));
  // state json
  std::string js=fresh.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"policy\"")!=std::string::npos);
  CHECK(js.find("\"allowedPct\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("copilot tour separazione completo chiedimi","copilot");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="gate-"+std::to_string(i);qq.name="Gateway "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("copilot",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("external","bozza draft",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("AI esterno bozza draft","external").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("gate-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"probe-steps","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("gatedepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

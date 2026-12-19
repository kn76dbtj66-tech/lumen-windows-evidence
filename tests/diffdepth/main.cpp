// S27.05 diffdepth tests: show diff/merge registry + real showdiff
// probe (synthetic base/ours/theirs, diff/merge3/patch round-trip,
// validation). No .lumen file read, merge never applied. TX OFF,
// stage intent only, physical output never inferred.
#include "lumen/diffdepth/diffdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::diffdepth;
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
  auto g1=generate("concerto tour merge assistito guidato completo 3 revisori, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.policy=="assisted");
  CHECK(g1.scope=="full");CHECK(g1.reviewers==3);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club merge nostro locale patch rapido","club");
  CHECK(g2.policy=="ours");CHECK(g2.scope=="patch");CHECK(validate(g2));
  auto g3=generate("spettacolo teatrale merge loro remoto preciso accurato","theatre");
  CHECK(g3.policy=="theirs");CHECK(g3.auto_target_pct==90);
  CHECK(g3.conflict_tolerance_pct==10);CHECK(g3.strict_refs==1);
  CHECK(validate(g3));
  auto g4=generate("broadcast studio merge rigoroso strict conflitti controllo riferimenti","broadcast");
  CHECK(g4.policy=="strict");CHECK(g4.scope=="conflicts");CHECK(validate(g4));
  auto g5=generate("accendi output fisico dmx out applica allo show","custom");
  CHECK(g5.output_enabled==0);CHECK(g5.note.find("TX OFF")!=std::string::npos);
  CHECK(validate(g5));
  auto g6=generate("merge manuale a mano senza add-add 8 sezioni 12 entita","custom");
  CHECK(g6.policy=="manual");CHECK(g6.allow_addadd==0);
  CHECK(g6.sections==8);CHECK(g6.probe_entities==12);CHECK(validate(g6));
  auto g7=generate("merge misto mixed delicato","custom");
  CHECK(g7.scope=="mixed");CHECK(validate(g7));
  // --- real showdiff probe metrics ---
  auto m1=merge_metrics(g1);
  CHECK(m1.entities_total==24);CHECK(m1.sections_used==4);
  CHECK(m1.conflicts>0);CHECK(m1.unresolved==0);  // assisted resolves
  CHECK(m1.addadd_conflicts>=4);  // field-level add/addCHECK(m1.auto_merged>0);
  CHECK(m1.patch_ops>0);CHECK(m1.changed>0);
  CHECK(m1.roundtrip_ok);CHECK(m1.validation_issues==0);
  CHECK(m1.coverage_pct==100);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.policy_name=="assisted");
  auto m4=merge_metrics(g4);
  CHECK(m4.unresolved>0);CHECK(m4.unresolved==m4.conflicts);  // strict manual
  CHECK(m4.coverage_pct<100);CHECK(m4.roundtrip_ok);
  CHECK(m4.violations.find("unresolved-present")!=std::string::npos);
  auto m2=merge_metrics(g2);
  CHECK(m2.unresolved==0);CHECK(m2.sections_used==1);  // patch scope halves (2->1)
  Profile noRev=g1;noRev.reviewers=0;
  CHECK(merge_metrics(noRev).violations.find("no-reviewer")!=std::string::npos);
  CHECK(!merge_metrics(noRev).within_budget);
  Profile noAdd=g1;noAdd.allow_addadd=0;
  CHECK(merge_metrics(noAdd).violations.find("addadd-not-allowed")!=std::string::npos);
  Profile tiny=g1;tiny.conflict_budget=1;
  CHECK(merge_metrics(tiny).violations.find("conflicts-over-budget")!=std::string::npos);
  Profile zeroB=g1;zeroB.conflict_budget=0;
  CHECK(merge_metrics(zeroB).violations.find("conflict-budget-zero")!=std::string::npos);
  // determinism: same profile, same checksum
  CHECK(merge_metrics(g1).checksum==m1.checksum);
  Profile bias=g1;bias.ours_bias_pct=10;
  CHECK(merge_metrics(bias).checksum!=m1.checksum);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.policy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.sections=17;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_entities=33;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("diff-concert-assisted")!=nullptr);
  CHECK(r.find("diff-theatre-theirs")->locked);
  CHECK(stats(*r.find("diff-concert-assisted")).stageable);
  CHECK(!stats(*r.find("diff-broadcast-strict")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="diff-test";q.name="Test Merge";
  CHECK(r.upsert(q,&err));CHECK(r.find("diff-test")!=nullptr);
  CHECK(r.duplicate("diff-test","diff-test2",&err));
  CHECK(!r.duplicate("diff-test","diff-test2",&err));
  CHECK(r.rename("diff-test2","Rinominato",&err));
  CHECK(r.move("diff-test2",-1,&err));
  CHECK(r.set_favorite("diff-test2",true,&err));
  CHECK(r.set_note("diff-test2","nota",&err));
  CHECK(r.set_locked("diff-test2",true,&err));
  CHECK(!r.remove("diff-test2",&err));
  CHECK(!r.rename("diff-test2","X",&err));
  Profile lockedEdit=*r.find("diff-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("diff-test2",false,&err));
  CHECK(r.remove("diff-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"diff-concert-assisted","diff-theatre-theirs","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"diff-concert-assisted"},"sections","",2);
  CHECK(br.changed==1);CHECK(r.find("diff-concert-assisted")->sections==6);
  br=r.batch({"diff-concert-assisted"},"sections","",99);
  CHECK(r.find("diff-concert-assisted")->sections==16);  // clamped
  br=r.batch({"diff-concert-assisted"},"policy","manual",0);
  CHECK(br.changed==1);CHECK(r.find("diff-concert-assisted")->policy=="manual");
  br=r.batch({"diff-concert-assisted"},"policy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"diff-concert-assisted"},"strict-refs","",0);
  CHECK(r.find("diff-concert-assisted")->strict_refs==0);
  br=r.batch({"diff-concert-assisted"},"allow-addadd","",0);
  CHECK(r.find("diff-concert-assisted")->allow_addadd==0);
  for(const char* op:{"auto-target","conflict-tolerance","history",
      "confidence-floor","reviewers","probe-entities","merge-budget",
      "conflict-budget","ours-bias","retries","snapshot-cache","confidence",
      "unresolved-cap-pct","cache-ttl","sample","min-headroom","unresolved-cap"})
    CHECK(r.batch({"diff-test"},op,"",1).changed<=1);
  br=r.batch({"diff-test"},"scope","mixed",0);
  CHECK(r.find("diff-test")->scope=="mixed");
  br=r.batch({"diff-test"},"purpose","club",0);
  CHECK(r.find("diff-test")->purpose=="club");
  br=r.batch({"diff-test"},"prefix-name","[T] ",0);
  CHECK(r.find("diff-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"diff-test"},"remove-tag","concert",0);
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
  CHECK(r.report(2).find("S27.05")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-DIFFDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-DIFFDEPTH-1\nP|diff-v1|V1|concert|assisted|full|4|80|18|4|35|2\nEND\n",&err));
  CHECK(r3.find("diff-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_policy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_policy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="diff-theatre-theirs";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_policy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("diff-theatre-theirs")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("diff-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","diff-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","diff-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));
  CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","merge nostro patch",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("coverage")!=std::string::npos);
  CHECK(r.preview(*prop).find("addAdd")!=std::string::npos);
  CHECK(r.explain(*prop).find("sintetico")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","merge nostro patch",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.auto_target_pct>prop->profile.auto_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("diff-concert-assisted",&err));
  CHECK(fresh.staged_intent().find("intent:diff:")!=std::string::npos);
  CHECK(!fresh.stage_intent("diff-broadcast-strict",&err));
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
      Profile base=generate("concerto tour assistito completo chiedimi","concert");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="diff-"+std::to_string(i);qq.name="Diff "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","merge nostro",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club merge nostro patch","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("diff-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"probe-entities","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("diffdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

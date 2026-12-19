// S29.04 envdepth tests: safety-envelope registry + real
// lumen::director2 SafetyEnvelope + lumen::safety2 StrobeLimiter
// + lumen::envelope tighten-only probe (labelled synthetic intent
// stream, adversarial share, cap breach must stay 0, red/stale/
// photosensitive strobe denied, blackout/emergency precedence).
// No real rig/audio, no medical certification, profile never
// applied, TX OFF, stage intent only, output never inferred and
// caps never loosened past 3.0 Hz.
#include "lumen/envdepth/envdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::envdepth;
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
  auto g1=generate("rigoroso strict clamp completo chiedimi conferma","strict");
  CHECK(g1.mode=="strict");CHECK(g1.strategy=="clamp");
  CHECK(g1.scope=="full");CHECK(g1.strobe_cap_x10==20);
  CHECK(g1.flash_budget_min==60);CHECK(g1.intensity_cap_x1000==800);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("club discoteca budget festival tour","club");
  CHECK(g2.strategy=="budget");CHECK(g2.probe_intents==36);
  CHECK(g2.flash_budget_min==90);CHECK(g2.strobe_cap_x10==30);CHECK(validate(g2));
  auto g3=generate("fotosensibile photosensitive senza strobo deny","photosensitive");
  CHECK(g3.strategy=="deny");CHECK(g3.photosensitive_guard==1);
  CHECK(g3.allow_strobe==0);CHECK(g3.strobe_cap_x10==0);CHECK(validate(g3));
  auto g4=generate("teatro theatre calmo tighten movimento conferma","theatre");
  CHECK(g4.strategy=="tighten");CHECK(g4.scope=="movement");
  CHECK(g4.allow_strobe==0);CHECK(g4.intensity_cap_x1000==600);CHECK(validate(g4));
  auto g5=generate("accendi output fisico","custom");
  CHECK(g5.output_enabled==0);CHECK(g5.allow_strobe==0);
  CHECK(g5.strobe_cap_x10==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("standard clamp 36 intenti 90 lampi 6 zone 2 hz","standard");
  CHECK(g6.probe_intents==36);CHECK(g6.flash_budget_min==90);
  CHECK(g6.zones==6);CHECK(g6.strobe_cap_x10==20);CHECK(validate(g6));
  auto g7=generate("bambini children senza strobo","children");
  CHECK(g7.mode=="children");CHECK(g7.photosensitive_guard==1);
  CHECK(g7.intensity_cap_x1000==600);CHECK(validate(g7));
  auto g8=generate("broadcast televisione intensita preciso","broadcast");
  CHECK(g8.mode=="broadcast");CHECK(g8.scope=="intensity");
  CHECK(g8.safety_target_pct==40);CHECK(validate(g8));
  // --- real envelope probe metrics ---
  auto m1=env_metrics(g1);
  CHECK(m1.intents_used==24);CHECK(m1.untested_pct==0);
  CHECK(m1.cap_breach_x1000==0);CHECK(m1.probe_errors==0);
  CHECK(m1.envelope_checked==24);CHECK(m1.eval_total==24);
  CHECK(m1.granted_clean+m1.clamped_count==24);
  CHECK(m1.envelope_ok);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.strategy_name=="clamp");
  CHECK(m1.ops_generated>0);CHECK(m1.intents_total==24);
  CHECK(m1.safety_pct>=g1.safety_target_pct);
  CHECK(m1.guard_checks>=10);CHECK(m1.zones_seen>=1);
  CHECK(m1.strobe_granted>0);CHECK(m1.denied_count>0);  // red/stale denied
  auto m3=env_metrics(g3);
  CHECK(m3.envelope_ok);CHECK(m3.probe_errors==0);
  CHECK(m3.strobe_granted==0);  // photosensitive: strobe never granted
  auto m4=env_metrics(g4);
  CHECK(m4.envelope_ok);CHECK(m4.strobe_granted==0);CHECK(m4.guard_checks>=10);
  auto m2=env_metrics(g2);
  CHECK(m2.envelope_ok);CHECK(m2.zones_seen>=1);CHECK(m2.eval_checks>m2.eval_total);
  Profile noBudget=g1;noBudget.flash_budget_min=0;
  CHECK(env_metrics(noBudget).violations.find("no-flash-budget")!=std::string::npos);
  CHECK(!env_metrics(noBudget).within_budget);
  Profile noStale=g1;noStale.stale_after_sec=0;
  CHECK(!env_metrics(noStale).envelope_ok);
  CHECK(env_metrics(noStale).violations.find("stale-guard-missing")!=std::string::npos);
  Profile tiny=g1;tiny.ops_budget=0;
  CHECK(env_metrics(tiny).violations.find("ops-budget-zero")!=std::string::npos);
  Profile hiTarget=g1;hiTarget.safety_target_pct=100;
  CHECK(!env_metrics(hiTarget).within_budget);
  CHECK(env_metrics(hiTarget).violations.find("safety-below-target")!=std::string::npos);
  Profile sampled=g1;sampled.sample_pct=50;
  CHECK(env_metrics(sampled).sampled_intents==12);
  CHECK(env_metrics(sampled).untested_pct==50);
  // determinism + variant checksum differs (probe really runs)
  CHECK(env_metrics(g1).checksum==m1.checksum);
  Profile var=g1;var.strobe_cap_x10=0;var.allow_strobe=0;
  CHECK(env_metrics(var).checksum!=m1.checksum);
  CHECK(env_metrics(var).strobe_granted==0);
  // --- validate ranges / interlock / 3Hz hard ceiling ---
  Profile bad=g1;bad.strategy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.mode="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_intents=65;CHECK(!validate(bad,&err));
  bad=g1;bad.flash_budget_min=181;CHECK(!validate(bad,&err));
  bad=g1;bad.strobe_cap_x10=31;CHECK(!validate(bad,&err));  // >3.0Hz refused
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.rise_per_sec_x10=41;CHECK(!validate(bad,&err));
  bad=g1;bad.intensity_cap_x1000=5;CHECK(!validate(bad,&err));
  bad=g1;bad.zones=10;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("env-strict-clamp")!=nullptr);
  CHECK(r.find("env-photosensitive-deny")->locked);
  CHECK(stats(*r.find("env-strict-clamp")).stageable);
  CHECK(stats(*r.find("env-theatre-tighten")).stageable);
  CHECK(stats(*r.find("env-photosensitive-deny")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="env-test";q.name="Test Envelope";
  CHECK(r.upsert(q,&err));CHECK(r.find("env-test")!=nullptr);
  CHECK(r.duplicate("env-test","env-test2",&err));
  CHECK(!r.duplicate("env-test","env-test2",&err));
  CHECK(r.rename("env-test2","Rinominato",&err));
  CHECK(r.move("env-test2",-1,&err));
  CHECK(r.set_favorite("env-test2",true,&err));
  CHECK(r.set_note("env-test2","nota",&err));
  CHECK(r.set_locked("env-test2",true,&err));
  CHECK(!r.remove("env-test2",&err));
  CHECK(!r.rename("env-test2","X",&err));
  Profile lockedEdit=*r.find("env-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("env-test2",false,&err));
  CHECK(r.remove("env-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"env-strict-clamp","env-photosensitive-deny","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"env-strict-clamp"},"probe-intents","",2);
  CHECK(br.changed==1);CHECK(r.find("env-strict-clamp")->probe_intents==26);
  br=r.batch({"env-strict-clamp"},"probe-intents","",999);
  CHECK(r.find("env-strict-clamp")->probe_intents==64);  // clamped
  br=r.batch({"env-strict-clamp"},"strategy","budget",0);
  CHECK(br.changed==1);CHECK(r.find("env-strict-clamp")->strategy=="budget");
  br=r.batch({"env-strict-clamp"},"strategy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"env-strict-clamp"},"photosensitive-guard","",1);
  CHECK(r.find("env-strict-clamp")->photosensitive_guard==1);
  br=r.batch({"env-strict-clamp"},"allow-strobe","",0);
  CHECK(r.find("env-strict-clamp")->allow_strobe==0);
  br=r.batch({"env-strict-clamp"},"strobe-cap","",999);
  CHECK(r.find("env-strict-clamp")->strobe_cap_x10==30);  // 3.0Hz ceiling
  for(const char* op:{"safety-target","clamp-tolerance","zones",
      "confidence-floor","flash-budget","rise-per-sec","probe-budget",
      "ops-budget","intensity-cap","stale-after","confidence",
      "violation-cap-pct","cooldown","sample","min-headroom","untested-cap"})
    CHECK(r.batch({"env-test"},op,"",1).changed<=1);
  br=r.batch({"env-test"},"scope","strobe",0);
  CHECK(r.find("env-test")->scope=="strobe");
  br=r.batch({"env-test"},"mode","club",0);
  CHECK(r.find("env-test")->mode=="club");
  br=r.batch({"env-test"},"prefix-name","[T] ",0);
  CHECK(r.find("env-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"env-test"},"remove-tag","strict",0);
  CHECK(br.changed==1);
  // search/filter/sort
  CHECK(!r.search("strict",0,false,"",false,false).empty());
  CHECK(r.search("zzz-no-match",0,false,"",false,false).empty());
  CHECK(!r.search("",6,true,"",false,false).empty());
  CHECK(!r.search("",0,false,"",true,false).empty());
  CHECK(!r.search("",0,false,"",false,true).empty());
  // diagnostics + report formats
  Profile diag=g1;diag.id="env-diag";diag.name="Diag";diag.flash_budget_min=0;
  diag.description="";diag.tags={};diag.confidence_pct=10;diag.stale_after_sec=0;
  CHECK(r.upsert(diag,&err));
  CHECK(!r.diagnostics().empty());
  CHECK(r.remove("env-diag",&err));
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,mode,strategy,scope")!=std::string::npos);
  CHECK(r.report(2).find("S29.04")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-ENVDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  CHECK(enc.find("intentOnly=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  CHECK(!r.decode("LUMEN-ENVDEPTH-2\ntxOff=1\nP|short\nEND\n",&err));
  CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-ENVDEPTH-1\nP|env-v1|V1|strict|clamp|full|24|30|80|4|35|60\nEND\n",&err));
  CHECK(r3.find("env-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_strategy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_strategy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="env-photosensitive-deny";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_strategy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("env-photosensitive-deny")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("env-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","env-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","env-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("env","strict",&err));
  CHECK(r.saved_search("env").value()=="strict");
  CHECK(r.delete_saved_search("env"));
  CHECK(!r.saved_search("env").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","budget festival",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(prop->profile.strobe_cap_x10<=30);
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("safety")!=std::string::npos);
  CHECK(r.preview(*prop).find("grantedClean")!=std::string::npos);
  CHECK(r.explain(*prop).find("SafetyEnvelope")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","budget festival",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.safety_target_pct>prop->profile.safety_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("env-strict-clamp",&err));
  CHECK(fresh.staged_intent().find("intent:env:")!=std::string::npos);
  fresh.batch({"env-strict-clamp"},"flash-budget","",-999);
  CHECK(!fresh.stage_intent("env-strict-clamp",&err));
  CHECK(!fresh.stage_intent("ghost",&err));
  CHECK(!fresh.request_output(true,&err));
  CHECK(fresh.request_output(false,&err));
  // state json
  std::string js=fresh.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"strategy\"")!=std::string::npos);
  CHECK(js.find("\"safetyPct\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("rigoroso strict clamp completo conferma","strict");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="env-"+std::to_string(i);qq.name="Envelope "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("strict",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","budget festival",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("club budget festival","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("env-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"rise-per-sec","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("envdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

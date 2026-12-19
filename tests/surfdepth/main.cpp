// S13.02 surfdepth tests: control-surface mapping registry +
// real lumen::surfmap + lumen::midisurf probe (synthetic layouts,
// absolute/relative/pickup/learn bindings, banks, feedback model,
// MIDI parser, descriptor round-trip). No device/USB/HID/output,
// TX OFF, stage intent only, output never inferred.
#include "lumen/surfdepth/surfdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::surfdepth;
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
  auto g1=generate("concerto tour pickup completo, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.policy=="pickup");
  CHECK(g1.scope=="full");CHECK(g1.surfaces==8);CHECK(g1.banks==4);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club encoder relativo","club");
  CHECK(g2.policy=="relative");CHECK(g2.scope=="encoders");
  CHECK(g2.surfaces==4);CHECK(g2.probe_steps==4);CHECK(validate(g2));
  auto g3=generate("spettacolo teatrale solo fader preciso accurato","theatre");
  CHECK(g3.policy=="absolute");CHECK(g3.scope=="faders");
  CHECK(g3.mapped_target_pct==90);CHECK(g3.conflict_cap_pct==5);CHECK(g3.deadband_x1000==25);
  CHECK(validate(g3));
  auto g4=generate("broadcast studio midi learn pulsanti automatico","broadcast");
  CHECK(g4.policy=="learn");CHECK(g4.scope=="buttons");CHECK(g4.learn_steps==2);CHECK(validate(g4));
  auto g5=generate("accendi output fisico","custom");
  CHECK(g5.output_enabled==0);CHECK(g5.policy=="learn");CHECK(g5.pickup==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("pickup senza feedback 8 superfici 12 passi 3 banchi","custom");
  CHECK(g6.policy=="pickup");CHECK(g6.allow_feedback==0);
  CHECK(g6.surfaces==8);CHECK(g6.probe_steps==12);CHECK(g6.banks==3);CHECK(validate(g6));
  auto g7=generate("encoder relativi","custom");
  CHECK(g7.policy=="relative");CHECK(g7.scope=="encoders");CHECK(validate(g7));
  // --- real surfmap+midisurf probe metrics ---
  auto m1=surf_metrics(g1);
  CHECK(m1.samples_total==256);CHECK(m1.surfaces_used==8);
  CHECK(m1.matched_events==224);CHECK(m1.bindings_generated==96);
  CHECK(m1.feedback_messages==96);CHECK(m1.roundtrip_error_x1000==0);CHECK(m1.learned_bindings==8);
  CHECK(m1.uncovered_pct==0);CHECK(m1.mapped_controls==96);CHECK(m1.unmapped_controls==0);
  CHECK(m1.controls_total==96);CHECK(m1.feedback_pct==100);CHECK(m1.pickup_waits==32);CHECK(m1.controls_max==12);
  CHECK(m1.feedback_surfaces==8);CHECK(m1.banks_seen==4);CHECK(m1.conflicts==0);
  CHECK(m1.surf_ok);CHECK(m1.mapped_pct==100);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.policy_name=="pickup");
  auto m3=surf_metrics(g3);
  CHECK(m3.surfaces_used==4);CHECK(m3.matched_events==16);CHECK(m3.bindings_generated==16);
  CHECK(m3.feedback_messages==16);CHECK(m3.feedback_surfaces==4);CHECK(m3.mapped_pct==100);
  CHECK(m3.surf_ok);CHECK(m3.mapped_controls==16);CHECK(m3.learned_bindings==4);
  CHECK(m3.controls_total==48);CHECK(m3.unmapped_controls==32);CHECK(m3.pickup_waits==32);
  auto m4=surf_metrics(g4);
  CHECK(m4.matched_events==64);CHECK(m4.uncovered_pct==0);CHECK(m4.feedback_messages==16);
  CHECK(m4.mapped_pct==100);CHECK(m4.feedback_surfaces==4);CHECK(m4.learned_bindings==8);
  CHECK(m4.controls_total==48);CHECK(m4.pickup_waits==0);
  auto m2=surf_metrics(g2);
  CHECK(m2.surfaces_used==4);CHECK(m2.matched_events==32);CHECK(m2.feedback_messages==16);
  CHECK(m2.feedback_surfaces==4);CHECK(m2.controls_max==12);CHECK(m2.learned_bindings==4);
  CHECK(m2.bindings_generated==16);CHECK(m2.unmapped_controls==32);
  Profile noBank=g1;noBank.banks=0;
  CHECK(surf_metrics(noBank).violations.find("no-bank")!=std::string::npos);
  CHECK(!surf_metrics(noBank).within_budget);CHECK(surf_metrics(noBank).samples_total==0);
  Profile oneBank=g2;oneBank.banks=1;
  CHECK(surf_metrics(oneBank).violations.find("single-bank-relative")!=std::string::npos);
  CHECK(surf_metrics(oneBank).bindings_generated==16);
  Profile noFb=generate("concerto pickup completo","concert");noFb.allow_feedback=0;
  CHECK(surf_metrics(noFb).feedback_surfaces==0);
  CHECK(surf_metrics(noFb).feedback_messages==0);
  Profile tiny=generate("concerto pickup completo","concert");tiny.binding_budget=1;
  CHECK(surf_metrics(tiny).violations.find("binding-over-budget")!=std::string::npos);
  Profile zeroB=tiny;zeroB.binding_budget=0;
  CHECK(surf_metrics(zeroB).violations.find("binding-budget-zero")!=std::string::npos);
  Profile win=g2;win.control_window=8;
  CHECK(!surf_metrics(win).surf_ok);
  CHECK(surf_metrics(win).violations.find("control-window-over")!=std::string::npos);
  Profile noLearn=g4;noLearn.learn_steps=0;
  CHECK(surf_metrics(noLearn).violations.find("learn-not-observed")!=std::string::npos);
  // determinism + policy checksum differs (probe really runs)
  CHECK(surf_metrics(g1).checksum==m1.checksum);
  Profile absVar=g1;absVar.policy="absolute";absVar.pickup=0;
  CHECK(surf_metrics(absVar).checksum!=m1.checksum);
  CHECK(surf_metrics(absVar).pickup_waits==0);
  Profile encVar=g1;encVar.scope="encoders";
  CHECK(surf_metrics(encVar).bindings_generated==32);
  CHECK(surf_metrics(encVar).unmapped_controls==64);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.policy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.surfaces=17;CHECK(!validate(bad,&err));
  bad=g1;bad.banks=9;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_steps=33;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("surf-concert-pickup")!=nullptr);
  CHECK(r.find("surf-theatre-faders")->locked);
  CHECK(stats(*r.find("surf-concert-pickup")).stageable);
  CHECK(stats(*r.find("surf-broadcast-learn")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="surf-test";q.name="Test Surface";
  CHECK(r.upsert(q,&err));CHECK(r.find("surf-test")!=nullptr);
  CHECK(r.duplicate("surf-test","surf-test2",&err));
  CHECK(!r.duplicate("surf-test","surf-test2",&err));
  CHECK(r.rename("surf-test2","Rinominato",&err));
  CHECK(r.move("surf-test2",-1,&err));
  CHECK(r.set_favorite("surf-test2",true,&err));
  CHECK(r.set_note("surf-test2","nota",&err));
  CHECK(r.set_locked("surf-test2",true,&err));
  CHECK(!r.remove("surf-test2",&err));
  CHECK(!r.rename("surf-test2","X",&err));
  Profile lockedEdit=*r.find("surf-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("surf-test2",false,&err));
  CHECK(r.remove("surf-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"surf-concert-pickup","surf-theatre-faders","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"surf-concert-pickup"},"surfaces","",2);
  CHECK(br.changed==1);CHECK(r.find("surf-concert-pickup")->surfaces==10);
  br=r.batch({"surf-concert-pickup"},"surfaces","",99);
  CHECK(r.find("surf-concert-pickup")->surfaces==16);  // clamped
  br=r.batch({"surf-concert-pickup"},"policy","relative",0);
  CHECK(br.changed==1);CHECK(r.find("surf-concert-pickup")->policy=="relative");
  br=r.batch({"surf-concert-pickup"},"policy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"surf-concert-pickup"},"pickup","",0);
  CHECK(r.find("surf-concert-pickup")->pickup==0);
  br=r.batch({"surf-concert-pickup"},"allow-feedback","",0);
  CHECK(r.find("surf-concert-pickup")->allow_feedback==0);
  for(const char* op:{"mapped-target","unmapped-tolerance","pages",
      "confidence-floor","banks","probe-steps","probe-budget",
      "binding-budget","deadband","learn-steps","control-window","confidence",
      "conflict-cap-pct","feedback-ms","sample","min-headroom","uncovered-cap"})
    CHECK(r.batch({"surf-test"},op,"",1).changed<=1);
  br=r.batch({"surf-test"},"scope","buttons",0);
  CHECK(r.find("surf-test")->scope=="buttons");
  br=r.batch({"surf-test"},"purpose","club",0);
  CHECK(r.find("surf-test")->purpose=="club");
  br=r.batch({"surf-test"},"prefix-name","[T] ",0);
  CHECK(r.find("surf-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"surf-test"},"remove-tag","concert",0);
  CHECK(br.changed==1);
  // search/filter/sort
  CHECK(!r.search("concert",0,false,"",false,false).empty());
  CHECK(r.search("zzz-no-match",0,false,"",false,false).empty());
  CHECK(!r.search("",6,true,"",false,false).empty());
  CHECK(!r.search("",0,false,"",true,false).empty());
  CHECK(!r.search("",0,false,"",false,true).empty());
  // diagnostics + report formats
  Profile diag=g1;diag.id="surf-diag";diag.name="Diag";diag.banks=0;
  diag.description="";diag.tags={};diag.confidence_pct=10;
  CHECK(r.upsert(diag,&err));
  CHECK(!r.diagnostics().empty());
  CHECK(r.remove("surf-diag",&err));
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,purpose,policy,scope")!=std::string::npos);
  CHECK(r.report(2).find("S13.02")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-SURFDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-SURFDEPTH-1\nP|surf-v1|V1|concert|absolute|full|4|80|70|2|35|2\nEND\n",&err));
  CHECK(r3.find("surf-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_policy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_policy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="surf-theatre-faders";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_policy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("surf-theatre-faders")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("surf-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","surf-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","surf-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));
  CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","encoder relativo",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("mapped")!=std::string::npos);
  CHECK(r.preview(*prop).find("mappedControls")!=std::string::npos);
  CHECK(r.explain(*prop).find("surfmap+midisurf")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","encoder relativo",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.mapped_target_pct>prop->profile.mapped_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("surf-concert-pickup",&err));
  CHECK(fresh.staged_intent().find("intent:surf:")!=std::string::npos);
  fresh.batch({"surf-concert-pickup"},"banks","",-99);
  CHECK(!fresh.stage_intent("surf-concert-pickup",&err));
  CHECK(!fresh.stage_intent("ghost",&err));
  CHECK(!fresh.request_output(true,&err));
  CHECK(fresh.request_output(false,&err));
  // state json
  std::string js=fresh.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"policy\"")!=std::string::npos);
  CHECK(js.find("\"mappedPct\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("concerto tour pickup completo chiedimi","concert");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="surf-"+std::to_string(i);qq.name="Surface "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","encoder relativo",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club encoder relativo","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("surf-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"probe-steps","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("surfdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

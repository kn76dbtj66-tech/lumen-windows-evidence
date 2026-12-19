// S29.06 arcdepth tests: setlist/show-arc registry +
// real lumen::audio6 sequenceSetlist + lumen::director4
// planSetlist/ShowArc probe (labelled synthetic tracks, arc
// adherence, transition quality, peak/encore placement, fatigue
// tightening). No real music/audio, no trained model, plan never
// applied, TX OFF, stage intent only, output never inferred.
#include "lumen/arcdepth/arcdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::arcdepth;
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
  auto g1=generate("arco crescita e chiusura setlist completo tour, chiedimi prima","build-cooldown");
  CHECK(g1.mode=="build-cooldown");CHECK(g1.strategy=="twoopt");
  CHECK(g1.scope=="full");CHECK(g1.songs==36);CHECK(g1.peak_songs==6);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("picco centrale festival peak-budget atto","peak-middle");
  CHECK(g2.strategy=="peak-budget");CHECK(g2.scope=="act");
  CHECK(g2.songs==36);CHECK(g2.acts==2);CHECK(validate(g2));
  auto g3=generate("teatro intimo calmo drammaturgia encore preciso accurato","build-cooldown");
  CHECK(g3.strategy=="dramaturgy");CHECK(g3.adherence_target_pct==65);
  CHECK(g3.conflict_cap_pct==10);CHECK(g3.energy_weight_x1000==700);CHECK(validate(g3));
  auto g4=generate("crescita build greedy veloce automatico conferma","build");
  CHECK(g4.strategy=="greedy");CHECK(g4.twoopt_passes==0);CHECK(g4.fatigue_guard==1);
  CHECK(g4.allow_resequence==1);CHECK(validate(g4));
  auto g5=generate("accendi output fisico","custom");
  CHECK(g5.output_enabled==0);CHECK(g5.allow_resequence==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("setlist senza riordino 30 brani 3 atti 2 encore","custom");
  CHECK(g6.allow_resequence==0);CHECK(g6.songs==30);
  CHECK(g6.acts==3);CHECK(g6.encore_songs==2);CHECK(validate(g6));
  auto g7=generate("piatto flat costante set","custom");
  CHECK(g7.mode=="flat");CHECK(g7.scope=="set");CHECK(validate(g7));
  // --- real audio6+director4 setlist probe metrics ---
  auto m1=arc_metrics(g1);
  CHECK(m1.songs_used==36);CHECK(m1.untested_pct==0);
  CHECK(m1.roundtrip_error_x1000==0);CHECK(m1.encores_placed==1);
  CHECK(m1.sequenced_songs==36);CHECK(m1.eval_total==35);
  CHECK(m1.good_transitions+m1.weak_transitions==35);CHECK(m1.conflicts==0);
  CHECK(m1.arc_ok);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.strategy_name=="twoopt");
  CHECK(m1.ops_generated>0);CHECK(m1.songs_total==36);
  CHECK(m1.adherence_pct>=g1.adherence_target_pct);
  CHECK(m1.fatigue_checks>0);CHECK(m1.acts_seen>=1);
  auto m3=arc_metrics(g3);
  CHECK(m3.arc_ok);CHECK(m3.conflicts==0);CHECK(m3.sequenced_songs==m3.sampled_songs);
  auto m4=arc_metrics(g4);
  CHECK(m4.arc_ok);CHECK(m4.fatigue_checks>0);CHECK(m4.encores_placed==1);
  auto m2=arc_metrics(g2);
  CHECK(m2.arc_ok);CHECK(m2.acts_seen>=1);CHECK(m2.eval_checks>m2.eval_total);
  Profile noCap=g1;noCap.peak_songs=0;
  CHECK(arc_metrics(noCap).violations.find("no-peak-song-cap")!=std::string::npos);
  CHECK(!arc_metrics(noCap).within_budget);
  Profile oneCap=g1;oneCap.peak_songs=1;oneCap.acts=4;
  CHECK(arc_metrics(oneCap).violations.find("peak-songs-over-cap")!=std::string::npos);
  Profile frozen=generate("arco setlist completo","build-cooldown");frozen.allow_resequence=0;
  CHECK(arc_metrics(frozen).sequenced_songs==0);
  CHECK(arc_metrics(frozen).changed==0);
  Profile tiny=g1;tiny.ops_budget=0;
  CHECK(arc_metrics(tiny).violations.find("ops-budget-zero")!=std::string::npos);
  Profile win=g2;win.duration_target_min=8;
  CHECK(!arc_metrics(win).arc_ok);
  CHECK(arc_metrics(win).violations.find("duration-off-target")!=std::string::npos);
  Profile noSnap=g1;noSnap.encore_songs=0;
  CHECK(arc_metrics(noSnap).encores_placed==0);
  Profile trainOff=g4;trainOff.allow_resequence=0;
  CHECK(arc_metrics(trainOff).sequenced_songs==0);
  // determinism + variant checksum differs (probe really sequences)
  CHECK(arc_metrics(g1).checksum==m1.checksum);
  Profile stratVar=g1;stratVar.strategy="greedy";stratVar.twoopt_passes=0;stratVar.fatigue_guard=0;
  CHECK(arc_metrics(stratVar).checksum!=m1.checksum);
  Profile frozenVar=g1;frozenVar.allow_resequence=0;
  CHECK(arc_metrics(frozenVar).sequenced_songs==0);
  CHECK(arc_metrics(frozenVar).changed==0);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.strategy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.songs=65;CHECK(!validate(bad,&err));
  bad=g1;bad.peak_songs=17;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.twoopt_passes=9;CHECK(!validate(bad,&err));
  bad=g1;bad.energy_weight_x1000=5;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("arc-build-cooldown-twoopt")!=nullptr);
  CHECK(r.find("arc-theatre-dramaturgy")->locked);
  CHECK(stats(*r.find("arc-build-cooldown-twoopt")).stageable);
  CHECK(stats(*r.find("arc-build-greedy")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="arc-test";q.name="Test Setlist Arc";
  CHECK(r.upsert(q,&err));CHECK(r.find("arc-test")!=nullptr);
  CHECK(r.duplicate("arc-test","arc-test2",&err));
  CHECK(!r.duplicate("arc-test","arc-test2",&err));
  CHECK(r.rename("arc-test2","Rinominato",&err));
  CHECK(r.move("arc-test2",-1,&err));
  CHECK(r.set_favorite("arc-test2",true,&err));
  CHECK(r.set_note("arc-test2","nota",&err));
  CHECK(r.set_locked("arc-test2",true,&err));
  CHECK(!r.remove("arc-test2",&err));
  CHECK(!r.rename("arc-test2","X",&err));
  Profile lockedEdit=*r.find("arc-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("arc-test2",false,&err));
  CHECK(r.remove("arc-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"arc-build-cooldown-twoopt","arc-theatre-dramaturgy","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"arc-build-cooldown-twoopt"},"songs","",2);
  CHECK(br.changed==1);CHECK(r.find("arc-build-cooldown-twoopt")->songs==38);
  br=r.batch({"arc-build-cooldown-twoopt"},"songs","",999);
  CHECK(r.find("arc-build-cooldown-twoopt")->songs==64);  // clamped
  br=r.batch({"arc-build-cooldown-twoopt"},"strategy","dramaturgy",0);
  CHECK(br.changed==1);CHECK(r.find("arc-build-cooldown-twoopt")->strategy=="dramaturgy");
  br=r.batch({"arc-build-cooldown-twoopt"},"strategy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"arc-build-cooldown-twoopt"},"fatigue-guard","",0);
  CHECK(r.find("arc-build-cooldown-twoopt")->fatigue_guard==0);
  br=r.batch({"arc-build-cooldown-twoopt"},"allow-resequence","",0);
  CHECK(r.find("arc-build-cooldown-twoopt")->allow_resequence==0);
  for(const char* op:{"adherence-target","transition-tolerance","acts",
      "confidence-floor","peak-songs","twoopt-passes","probe-budget",
      "ops-budget","energy-weight","encore-songs","duration-target","confidence",
      "conflict-cap-pct","transition-gap","sample","min-headroom","untested-cap"})
    CHECK(r.batch({"arc-test"},op,"",1).changed<=1);
  br=r.batch({"arc-test"},"scope","act",0);
  CHECK(r.find("arc-test")->scope=="act");
  br=r.batch({"arc-test"},"mode","peak-middle",0);
  CHECK(r.find("arc-test")->mode=="peak-middle");
  br=r.batch({"arc-test"},"prefix-name","[T] ",0);
  CHECK(r.find("arc-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"arc-test"},"remove-tag","build-cooldown",0);
  CHECK(br.changed==1);
  // search/filter/sort
  CHECK(!r.search("build-cooldown",0,false,"",false,false).empty());
  CHECK(r.search("zzz-no-match",0,false,"",false,false).empty());
  CHECK(!r.search("",6,true,"",false,false).empty());
  CHECK(!r.search("",0,false,"",true,false).empty());
  CHECK(!r.search("",0,false,"",false,true).empty());
  // diagnostics + report formats
  Profile diag=g1;diag.id="arc-diag";diag.name="Diag";diag.peak_songs=0;
  diag.description="";diag.tags={};diag.confidence_pct=10;
  CHECK(r.upsert(diag,&err));
  CHECK(!r.diagnostics().empty());
  CHECK(r.remove("arc-diag",&err));
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,mode,strategy,scope")!=std::string::npos);
  CHECK(r.report(2).find("S29.06")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-ARCDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-ARCDEPTH-1\nP|arc-v1|V1|build-cooldown|twoopt|full|24|55|40|2|35|4\nEND\n",&err));
  CHECK(r3.find("arc-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_strategy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_strategy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="arc-theatre-dramaturgy";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_strategy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("arc-theatre-dramaturgy")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("arc-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","arc-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","arc-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("arc","build-cooldown",&err));
  CHECK(r.saved_search("arc").value()=="build-cooldown");
  CHECK(r.delete_saved_search("arc"));
  CHECK(!r.saved_search("arc").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("peak-middle","festival peak-budget",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("adherence")!=std::string::npos);
  CHECK(r.preview(*prop).find("goodTransitions")!=std::string::npos);
  CHECK(r.explain(*prop).find("audio6 sequenceSetlist")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("peak-middle","festival peak-budget",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.adherence_target_pct>prop->profile.adherence_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("arc-build-cooldown-twoopt",&err));
  CHECK(fresh.staged_intent().find("intent:arc:")!=std::string::npos);
  fresh.batch({"arc-build-cooldown-twoopt"},"peak-songs","",-99);
  CHECK(!fresh.stage_intent("arc-build-cooldown-twoopt",&err));
  CHECK(!fresh.stage_intent("ghost",&err));
  CHECK(!fresh.request_output(true,&err));
  CHECK(fresh.request_output(false,&err));
  // state json
  std::string js=fresh.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"strategy\"")!=std::string::npos);
  CHECK(js.find("\"adherencePct\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("arco setlist completo tour chiedimi","build-cooldown");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="arc-"+std::to_string(i);qq.name="Setlist Arc "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("build-cooldown",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("peak-middle","festival peak-budget",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("picco centrale festival peak-budget","peak-middle").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("arc-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"twoopt-passes","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("arcdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

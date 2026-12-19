// S24.04 learndepth tests: MIDI learn/feedback registry + real
// lumen::midi Parser/Cc14/Surface probe (synthetic byte stream,
// learn/conflict/timeout, takeover, feedback, echo suppression,
// mapping JSON). No OS MIDI backend/physical surface, profile
// never applied, TX OFF, stage intent only, output never inferred.
#include "lumen/learndepth/learndepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::learndepth;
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
  auto g1=generate("midi learn pickup completo chiedimi conferma preciso","learn");
  CHECK(g1.mode=="learn");CHECK(g1.strategy=="pickup");CHECK(g1.scope=="full");
  CHECK(g1.applied_target_pct==45);CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("superficie scale festival tour completo","surface");
  CHECK(g2.strategy=="scale");CHECK(g2.probe_messages==192);CHECK(g2.controls_count==16);CHECK(validate(g2));
  auto g3=generate("feedback led jump completo echo anti-loop","feedback");
  CHECK(g3.strategy=="jump");CHECK(g3.echo_suppress==1);CHECK(validate(g3));
  auto g4=generate("parser byte stream relativo conferma","parser");
  CHECK(g4.strategy=="relative");CHECK(g4.sysex_x10==20);CHECK(validate(g4));
  auto g5=generate("accendi output fisico","custom");
  CHECK(g5.output_enabled==0);CHECK(g5.allow_feedback==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("midi learn pickup 200 messaggi 12 controlli","learn");
  CHECK(g6.probe_messages==200);CHECK(g6.controls_count==12);CHECK(validate(g6));
  auto g7=generate("mapping mappa scala","mapping");
  CHECK(g7.mode=="mapping");CHECK(g7.resync_sec==10);CHECK(validate(g7));
  auto g8=generate("midi learn senza feedback","learn");
  CHECK(g8.allow_feedback==0);CHECK(validate(g8));
  // real midi probe
  auto m1=learn_metrics(g1);
  std::printf("m1 applied %d%% count %d learned %d conflict %d suppressed %d ignored %d dropped %d parsed %d feedbackBytes %d checks %d\n",
    m1.applied_pct,m1.applied_count,m1.learned_count,m1.conflict_count,m1.suppressed_count,
    m1.ignored_count,m1.dropped_count,m1.parsed_count,m1.feedback_bytes,m1.midi_checks);
  CHECK(m1.messages_used==96);CHECK(m1.untested_pct==0);
  CHECK(m1.output_granted==0);CHECK(m1.probe_errors==0);
  CHECK(m1.applied_pct>=g1.applied_target_pct);
  CHECK(m1.learn_ok2);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.strategy_name=="pickup");
  CHECK(m1.learned_count>=1);CHECK(m1.conflict_count>=1);
  CHECK(m1.suppressed_count>=1);CHECK(m1.feedback_bytes>0);
  CHECK(m1.dropped_count>0);CHECK(m1.parsed_count>96);
  CHECK(m1.timeout_count==1);CHECK(m1.midi_checks>=12);
  auto m3=learn_metrics(g3);CHECK(m3.probe_errors==0);CHECK(m3.feedback_bytes>0);
  auto m4=learn_metrics(g4);CHECK(m4.probe_errors==0);
  Profile noEcho=g1;noEcho.echo_window_ms=0;
  CHECK(learn_metrics(noEcho).violations.find("echo-window-missing")!=std::string::npos);
  CHECK(!learn_metrics(noEcho).within_budget);
  Profile noResync=g1;noResync.resync_sec=0;
  CHECK(!learn_metrics(noResync).learn_ok2);
  Profile tiny=g1;tiny.ops_budget=0;
  CHECK(learn_metrics(tiny).violations.find("ops-budget-zero")!=std::string::npos);
  Profile sampled=g1;sampled.sample_pct=50;
  CHECK(learn_metrics(sampled).sampled_messages==48);
  CHECK(learn_metrics(sampled).untested_pct==50);
  Profile big512=g1;big512.probe_messages=512;
  auto m512=learn_metrics(big512);
  CHECK(m512.messages_used==512);CHECK(m512.probe_errors==0);CHECK(m512.applied_pct>=40);
  CHECK(learn_metrics(g1).checksum==m1.checksum);
  Profile var=g1;var.controls_count=16;var.conflict_x10=0;
  CHECK(learn_metrics(var).checksum!=m1.checksum);
  CHECK(learn_metrics(var).conflict_count==0);
  // validate
  Profile bad=g1;bad.strategy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.mode="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_messages=513;CHECK(!validate(bad,&err));
  bad=g1;bad.controls_count=33;CHECK(!validate(bad,&err));
  bad=g1;bad.learn_timeout_ms=99;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.conflict_x10=41;CHECK(!validate(bad,&err));
  bad=g1;bad.echo_window_ms=2001;CHECK(!validate(bad,&err));
  // registry
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("learn-pickup-full")!=nullptr);
  CHECK(r.find("learn-feedback-jump")->locked);
  CHECK(stats(*r.find("learn-pickup-full")).stageable);
  CHECK(stats(*r.find("learn-parser-relative")).stageable);
  CHECK(stats(*r.find("learn-feedback-jump")).stageable);
  Profile q=g1;q.id="learn-test";q.name="Test Surface";
  CHECK(r.upsert(q,&err));CHECK(r.duplicate("learn-test","learn-test2",&err));
  CHECK(!r.duplicate("learn-test","learn-test2",&err));
  CHECK(r.rename("learn-test2","Rinominato",&err));
  CHECK(r.move("learn-test2",-1,&err));
  CHECK(r.set_favorite("learn-test2",true,&err));
  CHECK(r.set_note("learn-test2","nota",&err));
  CHECK(r.set_locked("learn-test2",true,&err));
  CHECK(!r.remove("learn-test2",&err));CHECK(!r.rename("learn-test2","X",&err));
  Profile lockedEdit=*r.find("learn-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("learn-test2",false,&err));
  CHECK(r.remove("learn-test2",&err));CHECK(!r.remove("ghost",&err));
  auto br=r.batch({"learn-pickup-full","learn-feedback-jump","ghost","ghost"},"add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  int before=r.find("learn-pickup-full")->probe_messages;
  br=r.batch({"learn-pickup-full"},"probe-messages","",2);
  CHECK(br.changed==1);CHECK(r.find("learn-pickup-full")->probe_messages==before+2);
  br=r.batch({"learn-pickup-full"},"probe-messages","",9999);
  CHECK(r.find("learn-pickup-full")->probe_messages==512);
  br=r.batch({"learn-pickup-full"},"strategy","scale",0);
  CHECK(br.changed==1);CHECK(r.find("learn-pickup-full")->strategy=="scale");
  br=r.batch({"learn-pickup-full"},"strategy","bogus",0);CHECK(br.changed==0);
  br=r.batch({"learn-pickup-full"},"echo-suppress","",1);
  CHECK(r.find("learn-pickup-full")->echo_suppress==1);
  br=r.batch({"learn-pickup-full"},"allow-feedback","",0);
  CHECK(r.find("learn-pickup-full")->allow_feedback==0);
  br=r.batch({"learn-pickup-full"},"controls","",999);
  CHECK(r.find("learn-pickup-full")->controls_count==32);
  for(const char* op:{"applied-target","ignored-tolerance","confidence-floor",
      "echo-window","conflict","probe-budget","ops-budget","learn-timeout",
      "sysex","resync","confidence","dropped-cap-pct","deadband","sample",
      "min-headroom","untested-cap"})
    CHECK(r.batch({"learn-test"},op,"",1).changed<=1);
  br=r.batch({"learn-test"},"scope","controls",0);
  CHECK(r.find("learn-test")->scope=="controls");
  br=r.batch({"learn-test"},"mode","surface",0);
  CHECK(r.find("learn-test")->mode=="surface");
  br=r.batch({"learn-test"},"prefix-name","[T] ",0);
  CHECK(r.find("learn-test")->name.rfind("[T] ",0)==0);
  CHECK(!r.search("learn",0,false,"",false,false).empty());
  CHECK(r.search("zzz-no-match",0,false,"",false,false).empty());
  CHECK(!r.search("",6,true,"",false,false).empty());
  CHECK(!r.search("",0,false,"",true,false).empty());
  CHECK(!r.search("",0,false,"",false,true).empty());
  Profile diag=g1;diag.id="learn-diag";diag.name="Diag";diag.echo_window_ms=0;
  diag.description="";diag.tags={};diag.confidence_pct=10;diag.resync_sec=0;
  CHECK(r.upsert(diag,&err));CHECK(!r.diagnostics().empty());
  CHECK(r.remove("learn-diag",&err));
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,mode,strategy,scope")!=std::string::npos);
  CHECK(r.report(2).find("S24.04")!=std::string::npos);
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-LEARNDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  CHECK(enc.find("intentOnly=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string beforeEnc=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==beforeEnc);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==beforeEnc);
  CHECK(!r.decode("LUMEN-LEARNDEPTH-2\ntxOff=1\nintentOnly=1\nP|short\nEND\n",&err));
  CHECK(r.encode()==beforeEnc);
  Registry r3;
  CHECK(r3.decode("LUMEN-LEARNDEPTH-1\nP|learn-v1|V1|learn|pickup|full|96|40|60|8|35|250\nEND\n",&err));
  CHECK(r3.find("learn-v1")!=nullptr);
  BatchResult ic;
  CHECK(r.import_strategy(enc,0,&err,&ic));
  CHECK(r.import_strategy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_strategy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="learn-feedback-jump";sp.name="Incoming";
  src.upsert(sp);
  CHECK(r.import_strategy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("learn-feedback-jump")->name!="Incoming");
  CHECK(r.add_template_from("learn-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","learn-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","learn-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("learn","pickup",&err));
  CHECK(r.saved_search("learn").value()=="pickup");
  CHECK(r.delete_saved_search("learn"));
  CHECK(!r.saved_search("learn").has_value());
  // AI 6/6
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("surface","pickup festival",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("applied")!=std::string::npos);
  CHECK(r.preview(*prop).find("appliedCount")!=std::string::npos);
  CHECK(r.explain(*prop).find("midi Parser")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("surface","pickup festival",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.applied_target_pct>prop->profile.applied_target_pct);
  CHECK(r.teach("edit",*prop,&err));CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  Registry fresh;
  CHECK(fresh.stage_intent("learn-pickup-full",&err));
  CHECK(fresh.staged_intent().find("intent:learn:")!=std::string::npos);
  fresh.batch({"learn-pickup-full"},"echo-window","",-9999);
  CHECK(!fresh.stage_intent("learn-pickup-full",&err));
  CHECK(!fresh.stage_intent("ghost",&err));
  CHECK(!fresh.request_output(true,&err));
  CHECK(fresh.request_output(false,&err));
  std::string js=fresh.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"appliedPct\"")!=std::string::npos);
  CHECK(js.find("\"appliedCount\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("midi learn pickup completo conferma","learn");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="learn-"+std::to_string(i);qq.name="Surface "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("learn",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("surface","pickup festival",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("surface pickup festival","surface").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("learn-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"conflict","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
    Profile p512=generate("midi learn pickup 512 messaggi","learn");
    int rep=0;
    double ms=bench_ms("probe512",512,[&]{
      Profile v=p512;v.echo_window_ms=250+(rep++);
      volatile int c=learn_metrics(v).applied_pct;(void)c;});
    std::printf("probe512 budget 16ms: %.3f ms %s\n",ms,ms<16?"PASS":"FAIL");
    CHECK(ms<16);
  }
  std::printf("learndepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

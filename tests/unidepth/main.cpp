// M3.01 unidepth tests: universe/channel engine registry + real
// core3 FastMergeEngine vs core DmxEngine parity probe (synthetic
// virtual frames, HTP/LTP/priorities/master/blackout, save/load).
// No physical output, profile never applied, TX OFF, stage intent
// only, output never inferred.
#include "lumen/unidepth/unidepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::unidepth;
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
  auto g1=generate("merge htp ltp completo chiedimi conferma preciso","merge");
  CHECK(g1.mode=="merge");CHECK(g1.strategy=="mixed");CHECK(g1.scope=="full");
  CHECK(g1.parity_target_pct==99);CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("priorita htp festival tour completo","priority");
  CHECK(g2.mode=="priority");CHECK(g2.strategy=="htp");CHECK(g2.probe_frames==192);CHECK(g2.universes_count==16);CHECK(validate(g2));
  auto g3=generate("dirty manuale completo conferma","dirty");
  CHECK(g3.mode=="dirty");CHECK(g3.strategy=="manual");CHECK(g3.dirty_guard==1);CHECK(g3.dirty_threshold==64);CHECK(validate(g3));
  auto g4=generate("blackout ultimo scrittore conferma","blackout");
  CHECK(g4.mode=="blackout");CHECK(g4.strategy=="ltp");CHECK(g4.allow_blackout==1);CHECK(validate(g4));
  auto g5=generate("accendi output fisico","custom");
  CHECK(g5.output_enabled==0);CHECK(g5.confirm_required==1);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("merge htp 200 frame 12 universi","merge");
  CHECK(g6.probe_frames==200);CHECK(g6.universes_count==12);CHECK(validate(g6));
  auto g7=generate("master 80 htp","master");
  CHECK(g7.mode=="master");CHECK(g7.master_pct==80);CHECK(validate(g7));
  auto g8=generate("blackout senza blackout","blackout");
  CHECK(g8.allow_blackout==0);CHECK(validate(g8));
  // real engine parity probe
  auto m1=uni_metrics(g1);
  std::printf("m1 parity %d%% count %d full %d ltp %d redundant %d mismatch %d skipped %d frames %d changed %d checks %d\n",
    m1.parity_pct,m1.parity_count,m1.full_merges,m1.ltp_writes,m1.redundant_writes,
    m1.mismatch_count,m1.skipped_universes,m1.frames_seen,m1.changed_channels,m1.engine_checks);
  CHECK(m1.frames_generated==96);CHECK(m1.mismatch_count==0);CHECK(m1.parity_pct==100);
  CHECK(m1.output_granted==0);CHECK(m1.probe_errors==0);
  CHECK(m1.parity_pct>=g1.parity_target_pct);
  CHECK(m1.uni_ok2);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.strategy_name=="mixed");
  CHECK(m1.full_merges>=1);CHECK(m1.ltp_writes>=1);
  CHECK(m1.channels_used>0);CHECK(m1.changed_channels>0);
  CHECK(m1.frames_seen==96);CHECK(m1.universes_seen==8);
  CHECK(m1.incremental_merges+m1.full_merges>0);CHECK(m1.engine_checks>=12);
  auto m3=uni_metrics(g3);CHECK(m3.probe_errors==0);CHECK(m3.changed_channels>0);
  auto m4=uni_metrics(g4);CHECK(m4.probe_errors==0);
  Profile noGuard=g1;noGuard.frame_interval_ms=0;
  CHECK(stats(noGuard).warnings>stats(g1).warnings);
  Profile noStealAfter=g1;noStealAfter.master_pct=0;
  CHECK(uni_metrics(noStealAfter).violations.find("master-dark")!=std::string::npos);
  Profile tiny=g1;tiny.channels_budget=0;
  CHECK(uni_metrics(tiny).violations.find("channels-budget-zero")!=std::string::npos);
  Profile sampled=g1;sampled.sample_pct=50;
  CHECK(uni_metrics(sampled).sampled_frames==48);
  CHECK(uni_metrics(sampled).frames_generated==48);
  Profile big512=g1;big512.probe_frames=512;
  auto m512=uni_metrics(big512);
  CHECK(m512.frames_generated==512);CHECK(m512.probe_errors==0);CHECK(m512.parity_pct==100);
  CHECK(uni_metrics(g1).checksum==m1.checksum);
  Profile var=g1;var.universes_count=16;var.ltp_share_x10=0;
  CHECK(uni_metrics(var).checksum!=m1.checksum);
  CHECK(uni_metrics(var).universes_seen==16);
  // validate
  Profile bad=g1;bad.strategy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.mode="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_frames=513;CHECK(!validate(bad,&err));
  bad=g1;bad.universes_count=33;CHECK(!validate(bad,&err));
  bad=g1;bad.dirty_threshold=513;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.ltp_share_x10=41;CHECK(!validate(bad,&err));
  bad=g1;bad.frame_interval_ms=2001;CHECK(!validate(bad,&err));
  // registry
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("uni-merge-full")!=nullptr);
  CHECK(r.find("uni-dirty-incr")->locked);
  CHECK(stats(*r.find("uni-merge-full")).stageable);
  CHECK(stats(*r.find("uni-blackout-master")).stageable);
  CHECK(stats(*r.find("uni-dirty-incr")).stageable);
  Profile q=g1;q.id="uni-test";q.name="Test Universe";
  CHECK(r.upsert(q,&err));CHECK(r.duplicate("uni-test","uni-test2",&err));
  CHECK(!r.duplicate("uni-test","uni-test2",&err));
  CHECK(r.rename("uni-test2","Rinominato",&err));
  CHECK(r.move("uni-test2",-1,&err));
  CHECK(r.set_favorite("uni-test2",true,&err));
  CHECK(r.set_note("uni-test2","nota",&err));
  CHECK(r.set_locked("uni-test2",true,&err));
  CHECK(!r.remove("uni-test2",&err));CHECK(!r.rename("uni-test2","X",&err));
  Profile lockedEdit=*r.find("uni-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("uni-test2",false,&err));
  CHECK(r.remove("uni-test2",&err));CHECK(!r.remove("ghost",&err));
  auto br=r.batch({"uni-merge-full","uni-dirty-incr","ghost","ghost"},"add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  int before=r.find("uni-merge-full")->probe_frames;
  br=r.batch({"uni-merge-full"},"probe-frames","",2);
  CHECK(br.changed==1);CHECK(r.find("uni-merge-full")->probe_frames==before+2);
  br=r.batch({"uni-merge-full"},"probe-frames","",9999);
  CHECK(r.find("uni-merge-full")->probe_frames==512);
  br=r.batch({"uni-merge-full"},"strategy","htp",0);
  CHECK(br.changed==1);CHECK(r.find("uni-merge-full")->strategy=="htp");
  br=r.batch({"uni-merge-full"},"strategy","bogus",0);CHECK(br.changed==0);
  br=r.batch({"uni-merge-full"},"dirty-guard","",1);
  CHECK(r.find("uni-merge-full")->dirty_guard==1);
  br=r.batch({"uni-merge-full"},"allow-blackout","",0);
  CHECK(r.find("uni-merge-full")->allow_blackout==0);
  br=r.batch({"uni-merge-full"},"universes","",999);
  CHECK(r.find("uni-merge-full")->universes_count==32);
  for(const char* op:{"parity-target","changed-tolerance","confidence-floor",
      "frame-interval","ltp-share","probe-budget","channels-budget","dirty-threshold",
      "htp-share","master-pct","confidence","mismatch-cap-pct","redundant-share","sample",
      "min-headroom","skipped-cap"})
    CHECK(r.batch({"uni-test"},op,"",1).changed<=1);
  br=r.batch({"uni-test"},"scope","universes",0);
  CHECK(r.find("uni-test")->scope=="universes");
  br=r.batch({"uni-test"},"mode","dirty",0);
  CHECK(r.find("uni-test")->mode=="dirty");
  br=r.batch({"uni-test"},"prefix-name","[T] ",0);
  CHECK(r.find("uni-test")->name.rfind("[T] ",0)==0);
  CHECK(!r.search("uni",0,false,"",false,false).empty());
  CHECK(r.search("zzz-no-match",0,false,"",false,false).empty());
  CHECK(!r.search("",6,true,"",false,false).empty());
  CHECK(!r.search("",0,false,"",true,false).empty());
  CHECK(!r.search("",0,false,"",false,true).empty());
  Profile diag=g1;diag.id="uni-diag";diag.name="Diag";diag.frame_interval_ms=0;
  diag.description="";diag.tags={};diag.confidence_pct=10;diag.master_pct=0;
  CHECK(r.upsert(diag,&err));CHECK(!r.diagnostics().empty());
  CHECK(r.remove("uni-diag",&err));
  CHECK(r.report(0).find("TX OFF")!=std::string::npos);
  CHECK(r.report(1).find("id,name,mode,strategy,scope")!=std::string::npos);
  CHECK(r.report(2).find("M3.01")!=std::string::npos);
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-UNIDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  CHECK(enc.find("intentOnly=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string beforeEnc=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==beforeEnc);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==beforeEnc);
  CHECK(!r.decode("LUMEN-UNIDEPTH-2\ntxOff=1\nintentOnly=1\nP|short\nEND\n",&err));
  CHECK(r.encode()==beforeEnc);
  Registry r3;
  CHECK(r3.decode("LUMEN-UNIDEPTH-1\nP|uni-v1|V1|merge|mixed|full|96|95|60|8|35|25\nEND\n",&err));
  CHECK(r3.find("uni-v1")!=nullptr);
  BatchResult ic;
  CHECK(r.import_strategy(enc,0,&err,&ic));
  CHECK(r.import_strategy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_strategy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="uni-dirty-incr";sp.name="Incoming";
  src.upsert(sp);
  CHECK(r.import_strategy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("uni-dirty-incr")->name!="Incoming");
  CHECK(r.add_template_from("uni-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","uni-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","uni-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("uni","mixed",&err));
  CHECK(r.saved_search("uni").value()=="mixed");
  CHECK(r.delete_saved_search("uni"));
  CHECK(!r.saved_search("uni").has_value());
  // AI 6/6
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("priority","htp festival",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("parity")!=std::string::npos);
  CHECK(r.preview(*prop).find("parityCount")!=std::string::npos);
  CHECK(r.explain(*prop).find("universe")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("priority","htp festival",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.parity_target_pct>prop->profile.parity_target_pct);
  CHECK(r.teach("edit",*prop,&err));CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  Registry fresh;
  CHECK(fresh.stage_intent("uni-merge-full",&err));
  CHECK(fresh.staged_intent().find("intent:universe:")!=std::string::npos);
  fresh.batch({"uni-merge-full"},"frame-interval","",-9999);
  CHECK(!fresh.stage_intent("uni-merge-full",&err));
  CHECK(!fresh.stage_intent("ghost",&err));
  CHECK(!fresh.request_output(true,&err));
  CHECK(fresh.request_output(false,&err));
  std::string js=fresh.state_json("",0,false,"",false,false);
  CHECK(js.find("\"txOff\":true")!=std::string::npos);
  CHECK(js.find("\"profiles\"")!=std::string::npos);
  CHECK(js.find("\"parityPct\"")!=std::string::npos);
  CHECK(js.find("\"parityCount\"")!=std::string::npos);
  CHECK(js.find("\"diagnostics\"")!=std::string::npos);
  if(bench){
    for(int n:{1000,5000}){
      Registry big;
      Profile base=generate("merge htp ltp completo conferma","merge");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="uni-"+std::to_string(i);qq.name="Universe "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("uni",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("priority","htp festival",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("priority htp festival","priority").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("uni-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"ltp-share","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
    Profile p512=generate("merge htp ltp 512 frame","merge");
    int rep=0;
    double ms=bench_ms("probe512",512,[&]{
      Profile v=p512;v.frame_interval_ms=25+(rep++);
      volatile int c=uni_metrics(v).parity_pct;(void)c;});
    std::printf("probe512 budget 16ms: %.3f ms %s\n",ms,ms<16?"PASS":"FAIL");
    CHECK(ms<16);
  }
  std::printf("unidepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}

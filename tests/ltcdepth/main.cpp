// S23.01 ltcdepth tests: LTC decode registry + real lumen::timecode
// probe (synthetic mono PCM variants, exact TC/user-bits/direction,
// measured fps, sync errors/glitches, lock/freewheel). No audio
// device/real LTC source, TX OFF, stage intent only, output never
// inferred.
#include "lumen/ltcdepth/ltcdepth.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::ltcdepth;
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
  auto g1=generate("concerto tour ltc 25 fps completo 4 varianti, chiedimi prima","concert");
  CHECK(g1.purpose=="concert");CHECK(g1.policy=="fps25");
  CHECK(g1.scope=="full");CHECK(g1.variants==4);
  CHECK(g1.confirm_required==1);CHECK(validate(g1));
  auto g2=generate("DJ club ltc 30 fps chunked rapido","club");
  CHECK(g2.policy=="fps30");CHECK(g2.scope=="chunked");CHECK(validate(g2));
  auto g3=generate("spettacolo teatrale ltc 24 fps film preciso accurato","theatre");
  CHECK(g3.policy=="fps24");CHECK(g3.lock_target_pct==90);
  CHECK(g3.jitter_tolerance_pct==5);CHECK(g3.strict_lock==1);
  CHECK(validate(g3));
  auto g4=generate("broadcast studio ltc 29.97 drop frame misto blocco rigoroso","broadcast");
  CHECK(g4.policy=="fps2997df");CHECK(g4.scope=="mixed");CHECK(validate(g4));
  auto g5=generate("genera ltc output audio trasmetti invia dmx","custom");
  CHECK(g5.output_enabled==0);
  CHECK(g5.note.find("TX OFF")!=std::string::npos);CHECK(validate(g5));
  auto g6=generate("ltc inverso reverse senza freewheel 6 flussi 12 frame 48 khz","custom");
  CHECK(g6.scope=="reverse");CHECK(g6.allow_freewheel==0);CHECK(g6.freewheel_steps==0);
  CHECK(g6.streams==6);CHECK(g6.probe_frames==12);CHECK(g6.sample_rate==48000);
  CHECK(validate(g6));
  auto g7=generate("ltc 44100 hz ampiezza 50 misto mixed","custom");
  CHECK(g7.scope=="mixed");CHECK(g7.sample_rate==44100);CHECK(g7.amplitude_pct==50);
  CHECK(validate(g7));
  // --- real lumen::timecode LTC decode probe metrics ---
  auto m1=ltc_metrics(g1);
  CHECK(m1.frames_total==24);CHECK(m1.streams_used==4);
  CHECK(m1.decoded_frames==24);CHECK(m1.locked_streams==4);
  CHECK(m1.direction_matches==24);CHECK(m1.glitches==0);CHECK(m1.sync_errors==0);
  CHECK(m1.dropped==0);CHECK(m1.exact_frames==24);CHECK(m1.unlocked_streams==0);
  CHECK(m1.missing_frames==0);CHECK(m1.measured_fps_x100==2500);
  CHECK(m1.freewheel_streams==4);CHECK(m1.variants_seen==4);
  CHECK(m1.userbit_matches==24);
  CHECK(m1.lock_ok);CHECK(m1.coverage_pct==100);CHECK(m1.within_budget);
  CHECK(m1.checksum.size()==16);CHECK(m1.rate_name=="fps25");
  auto m4=ltc_metrics(g4);
  CHECK(m4.streams_used==2);CHECK(m4.decoded_frames==12);CHECK(m4.locked_streams==2);
  CHECK(m4.coverage_pct==100);CHECK(m4.lock_ok);
  CHECK(m4.exact_frames==12);CHECK(m4.unlocked_streams==0);
  CHECK(m4.measured_fps_x100==2995);CHECK(m4.freewheel_streams==2);
  auto m2=ltc_metrics(g2);
  CHECK(m2.streams_used==2);CHECK(m2.decoded_frames==6);CHECK(m2.exact_frames==6);
  CHECK(m2.measured_fps_x100==3000);
  // all 8 signal variants over 8 streams: measured, one frame short
  // at 25fps (boundary), strict lock flags it honestly
  Profile all8=g1;all8.variants=8;all8.streams=8;
  auto m8=ltc_metrics(all8);
  CHECK(m8.frames_total==48);CHECK(m8.exact_frames==47);
  CHECK(m8.decoded_frames==47);CHECK(m8.locked_streams==8);
  CHECK(m8.freewheel_streams==8);CHECK(m8.variants_seen==8);
  CHECK(m8.violations.find("strict-lock-missing-frames")!=std::string::npos);
  CHECK(!m8.within_budget);
  Profile all8loose=all8;all8loose.strict_lock=0;
  CHECK(ltc_metrics(all8loose).within_budget);
  Profile noVar=g1;noVar.variants=0;
  CHECK(ltc_metrics(noVar).violations.find("no-variant")!=std::string::npos);
  CHECK(!ltc_metrics(noVar).within_budget);
  Profile noFw=g1;noFw.allow_freewheel=0;
  CHECK(ltc_metrics(noFw).freewheel_streams==0);
  Profile cap=g1;cap.history_cache=2;
  CHECK(!ltc_metrics(cap).lock_ok);
  CHECK(ltc_metrics(cap).violations.find("lock-incomplete")!=std::string::npos);
  CHECK(ltc_metrics(cap).violations.find("history-cache-over")!=std::string::npos);
  // determinism + rate/sample-rate change checksum (decode really runs)
  CHECK(ltc_metrics(g1).checksum==m1.checksum);
  Profile r30=g1;r30.policy="fps30";
  CHECK(ltc_metrics(r30).checksum!=m1.checksum);
  CHECK(ltc_metrics(r30).measured_fps_x100==3000);
  Profile sr44=g1;sr44.sample_rate=44100;
  CHECK(ltc_metrics(sr44).coverage_pct==100);
  CHECK(ltc_metrics(sr44).exact_frames==24);
  // --- validate ranges / interlock ---
  Profile bad=g1;bad.policy="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.scope="bogus";CHECK(!validate(bad,&err));
  bad=g1;bad.streams=9;CHECK(!validate(bad,&err));
  bad=g1;bad.output_enabled=1;CHECK(!validate(bad,&err));
  bad=g1;bad.id="";CHECK(!validate(bad,&err));
  bad=g1;bad.probe_frames=33;CHECK(!validate(bad,&err));
  bad=g1;bad.sample_rate=12345;CHECK(!validate(bad,&err));
  bad=g1;bad.amplitude_pct=2;CHECK(!validate(bad,&err));
  // --- registry defaults ---
  Registry r;
  CHECK(r.profiles().size()==4);CHECK(r.templates().size()==1);
  CHECK(r.find("ltc-concert-fps25")!=nullptr);
  CHECK(r.find("ltc-theatre-fps24")->locked);
  CHECK(stats(*r.find("ltc-concert-fps25")).stageable);
  CHECK(stats(*r.find("ltc-broadcast-fps2997df")).stageable);
  // CRUD + locked
  Profile q=g1;q.id="ltc-test";q.name="Test Decode";
  CHECK(r.upsert(q,&err));CHECK(r.find("ltc-test")!=nullptr);
  CHECK(r.duplicate("ltc-test","ltc-test2",&err));
  CHECK(!r.duplicate("ltc-test","ltc-test2",&err));
  CHECK(r.rename("ltc-test2","Rinominato",&err));
  CHECK(r.move("ltc-test2",-1,&err));
  CHECK(r.set_favorite("ltc-test2",true,&err));
  CHECK(r.set_note("ltc-test2","nota",&err));
  CHECK(r.set_locked("ltc-test2",true,&err));
  CHECK(!r.remove("ltc-test2",&err));
  CHECK(!r.rename("ltc-test2","X",&err));
  Profile lockedEdit=*r.find("ltc-test2");lockedEdit.name="Y";
  CHECK(!r.upsert(lockedEdit,&err));
  CHECK(r.set_locked("ltc-test2",false,&err));
  CHECK(r.remove("ltc-test2",&err));
  CHECK(!r.remove("ghost",&err));
  // batch counted locked/missing/dedupe, all ops
  auto br=r.batch({"ltc-concert-fps25","ltc-theatre-fps24","ghost","ghost"},
                  "add-tag","tour",0);
  CHECK(br.changed==1);CHECK(br.skipped_locked==1);CHECK(br.missing==1);
  br=r.batch({"ltc-concert-fps25"},"streams","",2);
  CHECK(br.changed==1);CHECK(r.find("ltc-concert-fps25")->streams==6);
  br=r.batch({"ltc-concert-fps25"},"streams","",99);
  CHECK(r.find("ltc-concert-fps25")->streams==8);  // clamped
  br=r.batch({"ltc-concert-fps25"},"policy","fps30",0);
  CHECK(br.changed==1);CHECK(r.find("ltc-concert-fps25")->policy=="fps30");
  br=r.batch({"ltc-concert-fps25"},"policy","bogus",0);
  CHECK(br.changed==0);
  br=r.batch({"ltc-concert-fps25"},"strict-lock","",0);
  CHECK(r.find("ltc-concert-fps25")->strict_lock==0);
  br=r.batch({"ltc-concert-fps25"},"allow-freewheel","",0);
  CHECK(r.find("ltc-concert-fps25")->allow_freewheel==0);
  for(const char* op:{"lock-target","jitter-tolerance","event-history",
      "confidence-floor","variants","probe-frames","decode-budget",
      "sync-budget","sample-rate","freewheel-steps","history-cache","confidence",
      "error-cap-pct","freewheel-frames","amplitude","min-headroom","error-cap"})
    CHECK(r.batch({"ltc-test"},op,"",1).changed<=1);
  br=r.batch({"ltc-test"},"scope","mixed",0);
  CHECK(r.find("ltc-test")->scope=="mixed");
  br=r.batch({"ltc-test"},"purpose","club",0);
  CHECK(r.find("ltc-test")->purpose=="club");
  br=r.batch({"ltc-test"},"prefix-name","[T] ",0);
  CHECK(r.find("ltc-test")->name.rfind("[T] ",0)==0);
  br=r.batch({"ltc-test"},"remove-tag","concert",0);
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
  CHECK(r.report(2).find("S23.01")!=std::string::npos);
  // codec round-trip + safety header + corrupt/txOff rejected intact
  std::string enc=r.encode();
  CHECK(enc.rfind("LUMEN-LTCDEPTH-2",0)==0);
  CHECK(enc.find("txOff=1")!=std::string::npos);
  Registry r2;CHECK(r2.decode(enc,&err));
  CHECK(r2.profiles().size()==r.profiles().size());
  std::string before=r.encode();
  std::string tx=enc;tx.replace(tx.find("txOff=1"),7,"txOff=0");
  CHECK(!r.decode(tx,&err));CHECK(r.encode()==before);
  CHECK(!r.decode("garbage",&err));CHECK(r.encode()==before);
  // v1 codec
  Registry r3;
  CHECK(r3.decode("LUMEN-LTCDEPTH-1\nP|ltc-v1|V1|concert|fps25|full|4|80|5|4|35|4\nEND\n",&err));
  CHECK(r3.find("ltc-v1")!=nullptr);
  // import policies reject/skip/replace-unlocked/rename, locked safe
  BatchResult ic;
  CHECK(r.import_policy(enc,1,&err,&ic));CHECK(ic.changed==0);
  CHECK(r.import_policy(enc,3,&err,&ic));CHECK(ic.changed>0);
  Registry src;Profile sp=g2;sp.id="ltc-theatre-fps24";sp.name="Incoming";
  src.upsert(sp);  // locked in r: replace must skip
  CHECK(r.import_policy(src.encode(),2,&err,&ic));
  CHECK(ic.skipped_locked==1);
  CHECK(r.find("ltc-theatre-fps24")->name!="Incoming");
  // templates + saved search
  CHECK(r.add_template_from("ltc-test","tpl-test","Tpl Test",&err));
  CHECK(r.rename_template("tpl-test","Tpl Rinominato",&err));
  CHECK(r.instantiate_template("tpl-test","ltc-from-tpl","Da Template",&err));
  CHECK(!r.instantiate_template("tpl-test","ltc-from-tpl","Dup",&err));
  CHECK(r.remove_template("tpl-test",&err));
  CHECK(r.save_search("concert","concert",&err));
  CHECK(r.saved_search("concert").value()=="concert");
  CHECK(r.delete_saved_search("concert"));
  CHECK(!r.saved_search("concert").has_value());
  // AI 6/6 registry-only
  CHECK(r.ai_read().find("TX OFF")!=std::string::npos);
  auto prop=r.propose("club","ltc 30 fps chunked",false,90,&err);
  CHECK(prop.has_value());CHECK(validate(prop->profile));
  CHECK(r.preview(*prop).find("registry only")!=std::string::npos);
  CHECK(r.preview(*prop).find("coverage")!=std::string::npos);
  CHECK(r.preview(*prop).find("exactFrames")!=std::string::npos);
  CHECK(r.explain(*prop).find("sintetico")!=std::string::npos);
  size_t pn=r.profiles().size();
  CHECK(r.apply_proposal(*prop,&err));CHECK(r.profiles().size()>=pn);
  CHECK(r.teach("reject",*prop,&err));
  auto prop2=r.propose("club","ltc 30 fps chunked",false,90,&err);
  CHECK(prop2.has_value());
  CHECK(prop2->profile.scope!=prop->profile.scope||
        prop2->profile.lock_target_pct>prop->profile.lock_target_pct);
  CHECK(r.teach("edit",*prop,&err));
  CHECK(r.teach("accept",*prop,&err));
  CHECK(!r.teach("maybe",*prop,&err));
  // stage intent only + refusals + output interlock
  Registry fresh;
  CHECK(fresh.stage_intent("ltc-concert-fps25",&err));
  CHECK(fresh.staged_intent().find("intent:ltc:")!=std::string::npos);
  fresh.batch({"ltc-concert-fps25"},"variants","",-4);
  CHECK(!fresh.stage_intent("ltc-concert-fps25",&err));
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
      Profile base=generate("concerto tour ltc 25 fps completo chiedimi","concert");
      for(int i=0;i<n;i++){Profile qq=base;
        qq.id="ltc-"+std::to_string(i);qq.name="Ltc "+std::to_string(i);
        big.upsert(qq);}
      bench_ms("search",n,[&]{volatile size_t s=big.search("concert",6,true,"",false,false).size();(void)s;});
      bench_ms("state",n,[&]{volatile size_t s=big.state_json("",0,false,"",false,false).size();(void)s;});
      bench_ms("propose",n,[&]{auto pr=big.propose("club","ltc 30 fps",false,80);volatile bool ok=pr.has_value();(void)ok;});
      bench_ms("generate",n,[&]{volatile int c=generate("DJ club ltc 30 fps chunked","club").confidence_pct;(void)c;});
      std::vector<std::string> ids;for(int i=0;i<100;i++)ids.push_back("ltc-"+std::to_string(i));
      bench_ms("batch100",n,[&]{volatile int c=big.batch(ids,"probe-frames","",1).changed;(void)c;});
      bench_ms("report-csv",n,[&]{volatile size_t s=big.report(1).size();(void)s;});
      bench_ms("export",n,[&]{volatile size_t s=big.encode().size();(void)s;});
      std::string data=big.encode();
      bench_ms("import",n,[&]{Registry t;t.decode(data);volatile size_t s=t.profiles().size();(void)s;});
    }
  }
  std::printf("ltcdepth: %d/%d passed\n",g_pass,g_pass+g_fail);
  return g_fail?1:0;
}
